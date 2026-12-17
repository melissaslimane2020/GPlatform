#include "GPlatform/Renderer/SnapshotAssetLoader.hpp"

#include <algorithm>
#include <cwctype>

namespace GPlatform::Resources
{
    std::shared_ptr<const SnapshotLoadedAsset> SnapshotAssetLoader::LoadEmbedded(
        const SnapshotDependencyNode& dependency, std::stop_token cancellation)
    {
        if (cancellation.stop_requested() || dependency.assetId.empty()) return {};
        auto result = std::make_shared<SnapshotLoadedAsset>();
        result->kind = dependency.kind;
        if (dependency.kind == SnapshotAssetKind::Material && dependency.embeddedMaterial)
            result->value = dependency.embeddedMaterial;
        else if (dependency.kind == SnapshotAssetKind::Texture && dependency.embeddedTexture)
            result->value = dependency.embeddedTexture;
        else
            return {};
        return result;
    }

    std::shared_ptr<const SnapshotLoadedAsset> SnapshotAssetLoader::Load(
        std::shared_ptr<const Project::AssetRegistrySnapshot> snapshot,
        std::filesystem::path projectRoot, const std::string& assetId,
        SnapshotAssetKind kind, std::stop_token cancellation,
        const Project::AssetImport::ImportLimits& limits, const std::string& variant)
    {
        if (!snapshot || assetId.empty() || projectRoot.empty() || cancellation.stop_requested())
            return {};
        const auto* record = snapshot->FindById(assetId);
        if (!record) return {};

        Project::AssetImport::SecureAssetPathResolver resolver(std::move(projectRoot));
        Project::AssetImport::ResolvedAssetFile resolved;
        Project::AssetImport::ImportDiagnostic diagnostic;
        if (!resolver.ResolveProjectFile(record->relativePath, limits, resolved, diagnostic))
            return {};
        if (cancellation.stop_requested()) return {};

        auto result = std::make_shared<SnapshotLoadedAsset>();
        result->kind = kind;
        switch (kind)
        {
        case SnapshotAssetKind::Mesh:
        {
            if (record->type != Project::AssetType::Model &&
                record->type != Project::AssetType::NativeMesh) return {};
            auto extension = resolved.absolutePath.extension().wstring();
            std::transform(extension.begin(), extension.end(), extension.begin(),
                [](wchar_t value) { return static_cast<wchar_t>(std::towlower(value)); });
            std::shared_ptr<Project::MeshAsset> mesh;
            if (record->type == Project::AssetType::NativeMesh)
                mesh = Project::AssetPipeline::ImportNativeMesh(resolved.absolutePath, limits);
            else if (extension == L".obj")
                mesh = Project::AssetPipeline::ImportObj(resolved.absolutePath, limits);
            else
                mesh = Project::AssetPipeline::ImportInterchange(
                    resolved.absolutePath, limits, resolver.ProjectRoot(), cancellation);
            if (!mesh || cancellation.stop_requested()) return {};

            // MTL definitions are not merged into the mesh payload. The graph builder
            // inspects library metadata on this worker and emits independently cached variants.
            auto dependencyGraph = SnapshotAssetDependencyGraphBuilder::BuildMesh(
                snapshot, resolver.ProjectRoot(), *record, *mesh, limits);
            if (!dependencyGraph.Valid() || cancellation.stop_requested()) return {};
            for (const auto& binding : dependencyGraph.materialBindings)
            {
                const auto found = std::find_if(mesh->materials.begin(), mesh->materials.end(),
                    [&](const Project::MaterialDefinition& material) { return material.name == binding.materialName; });
                if (found == mesh->materials.end()) continue;
                found->materialAssetId = binding.materialAssetId;
                found->materialAssetVariant = binding.materialVariant;
                found->diffuseTextureAssetId = binding.textureAssetId;
                // The immutable dependency node owns embedded image bytes now.
                // Do not retain a second copy through the parent Mesh payload.
                found->embeddedDiffuseTexture.reset();
            }
            result->dependencies = std::move(dependencyGraph);

            // Diffuse textures are not decoded as part of the mesh payload.
            mesh->sourcePath = resolved.absolutePath;
            result->value = std::shared_ptr<const Project::MeshAsset>(std::move(mesh));
            break;
        }
        case SnapshotAssetKind::Material:
        {
            if (record->type != Project::AssetType::Material) return {};
            auto material = Project::AssetPipeline::ImportMtl(resolved.absolutePath, variant);
            if (!material || cancellation.stop_requested()) return {};
            material->sourcePath = resolved.absolutePath;
            auto dependencyGraph = SnapshotAssetDependencyGraphBuilder::BuildMaterial(
                snapshot, resolver.ProjectRoot(), *record, limits, variant);
            if (!dependencyGraph.Valid() || cancellation.stop_requested()) return {};
            material->materialAssetId = record->id;
            material->materialAssetVariant = variant;
            if (!dependencyGraph.materialBindings.empty())
                material->diffuseTextureAssetId = dependencyGraph.materialBindings.front().textureAssetId;
            result->dependencies = std::move(dependencyGraph);
            result->value = std::shared_ptr<const Project::MaterialDefinition>(std::move(material));
            break;
        }
        case SnapshotAssetKind::Texture:
        {
            if (record->type != Project::AssetType::Texture) return {};
            auto texture = Project::AssetPipeline::ImportTexture(resolved.absolutePath, limits);
            if (!texture || cancellation.stop_requested()) return {};
            texture->sourcePath = resolved.absolutePath;
            result->value = std::shared_ptr<const Project::TextureAsset>(std::move(texture));
            break;
        }
        }
        return result;
    }
}
