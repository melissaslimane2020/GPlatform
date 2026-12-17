#include "GPlatform/Renderer/SnapshotAssetLoader.hpp"

#include <algorithm>
#include <cwctype>

namespace GPlatform::Resources
{
    std::shared_ptr<const SnapshotLoadedAsset> SnapshotAssetLoader::Load(
        std::shared_ptr<const Project::AssetRegistrySnapshot> snapshot,
        std::filesystem::path projectRoot, const std::string& assetId,
        SnapshotAssetKind kind, std::stop_token cancellation,
        const Project::AssetImport::ImportLimits& limits)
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

            // Resolve OBJ/Interchange material libraries from the same immutable
            // project root. Every dependency is sandbox-checked before parsing.
            std::uint32_t dependencyCount = 0;
            for (const auto& libraryReferenceValue : mesh->materialLibraryPaths)
            {
                if (cancellation.stop_requested() || ++dependencyCount > limits.maxDependencies)
                    return {};
                auto libraryReference = libraryReferenceValue;
                if (libraryReference.is_absolute())
                    libraryReference = libraryReference.lexically_relative(resolved.absolutePath.parent_path());
                Project::AssetImport::ResolvedAssetFile libraryFile;
                if (!resolver.ResolveDependencyFile(resolved.absolutePath, libraryReference,
                    limits, libraryFile, diagnostic)) return {};
                auto library = Project::AssetPipeline::ImportMtlLibrary(libraryFile.absolutePath, limits);
                if (!library) return {};
                for (auto& material : mesh->materials)
                {
                    if (!material.sourcePath.empty()) continue;
                    const auto found = std::find_if(library->materials.begin(), library->materials.end(),
                        [&](const Project::MaterialDefinition& candidate) { return candidate.name == material.name; });
                    if (found != library->materials.end()) material = *found;
                }
            }
            // Discover registry-backed material and texture dependencies on the worker.
            // The graph is carried with the immutable payload for non-blocking publication.
            auto dependencyGraph = SnapshotAssetDependencyGraphBuilder::BuildMesh(
                snapshot, resolver.ProjectRoot(), *record, *mesh, limits);
            if (!dependencyGraph.Valid() || cancellation.stop_requested()) return {};
            result->dependencies = std::move(dependencyGraph);

            // Diffuse textures are not decoded as part of the mesh payload.
            mesh->sourcePath = resolved.absolutePath;
            result->value = std::shared_ptr<const Project::MeshAsset>(std::move(mesh));
            break;
        }
        case SnapshotAssetKind::Material:
        {
            if (record->type != Project::AssetType::Material) return {};
            auto material = Project::AssetPipeline::ImportMtl(resolved.absolutePath);
            if (!material || cancellation.stop_requested()) return {};
            material->sourcePath = resolved.absolutePath;
            auto dependencyGraph = SnapshotAssetDependencyGraphBuilder::BuildMaterial(
                snapshot, resolver.ProjectRoot(), *record, limits);
            if (!dependencyGraph.Valid() || cancellation.stop_requested()) return {};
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
