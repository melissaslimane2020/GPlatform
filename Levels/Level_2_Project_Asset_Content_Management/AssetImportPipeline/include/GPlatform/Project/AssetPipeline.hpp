#pragma once

#include "GPlatform/Core/ResourceManager.hpp"
#include "GPlatform/Project/AssetRegistry.hpp"
#include "GPlatform/Modeling/Geometry/MeshSerializer.hpp"
#include "GPlatform/Project/AssetImport/ImportContracts.hpp"
#include "GPlatform/Project/AssetImport/CIR.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <stop_token>
#include <utility>
#include <vector>

namespace GPlatform::Project
{
    struct MeshVertex
    {
        float position[3]{};
        float normal[3]{};
        float texcoord[2]{};
    };

    struct TextureAsset;

    struct MaterialDefinition
    {
        std::string name;
        std::array<float, 3> diffuseColor{1.0f, 1.0f, 1.0f};
        float opacity = 1.0f;
        std::filesystem::path diffuseTexture;
        std::shared_ptr<TextureAsset> embeddedDiffuseTexture;
        std::string materialAssetId;
        std::string materialAssetVariant;
        std::string diffuseTextureAssetId;
        std::filesystem::path sourcePath;
    };

    struct MaterialLibrary
    {
        std::vector<MaterialDefinition> materials;
        std::vector<std::filesystem::path> materialLibraryPaths;
        std::filesystem::path sourcePath;
    };

    struct TextureAsset
    {
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::vector<std::uint8_t> rgba8;
        std::filesystem::path sourcePath;
    };

    struct MaterialRange
    {
        std::uint32_t firstIndex = 0;
        std::uint32_t indexCount = 0;
        std::string materialName;
    };

    struct MeshAsset
    {
        std::vector<MeshVertex> vertices;
        std::vector<std::uint32_t> indices;
        std::vector<MaterialRange> materialRanges;
        std::vector<MaterialDefinition> materials;
        // Source material libraries are retained as dependency references so the runtime
        // can resolve them into independently cached material resources.
        std::vector<std::filesystem::path> materialLibraryPaths;
        std::filesystem::path sourcePath;
    };

    class AssetPipeline final
    {
    public:
        AssetPipeline(const AssetRegistry& registry, Core::ResourceManager& resources,
                      std::filesystem::path projectRoot)
            : m_registry(registry), m_resources(resources), m_projectRoot(std::move(projectRoot)) {}

        [[nodiscard]] std::shared_ptr<MeshAsset> LoadModel(const std::string& assetId, const AssetImport::ImportLimits& limits = {}, std::stop_token cancellation = {}) const;
        [[nodiscard]] AssetImport::ImportResult<std::shared_ptr<MeshAsset>> LoadModelWithDiagnostics(
            const std::string& assetId, const AssetImport::ImportLimits& limits = {}, std::stop_token cancellation = {}) const;
        [[nodiscard]] std::shared_ptr<TextureAsset> LoadTexture(const std::string& assetId, const AssetImport::ImportLimits& limits = {}) const;
        [[nodiscard]] std::shared_ptr<MaterialDefinition> LoadMaterial(
            const std::filesystem::path& relativePath, const AssetImport::ImportLimits& limits = {}) const;
        [[nodiscard]] std::shared_ptr<MaterialDefinition> LoadMaterialById(const std::string& assetId, const AssetImport::ImportLimits& limits = {}) const;

        [[nodiscard]] static std::shared_ptr<MeshAsset> ImportObj(const std::filesystem::path& path, const AssetImport::ImportLimits& limits = {});
        [[nodiscard]] static std::shared_ptr<MeshAsset> ImportInterchange(const std::filesystem::path& path, const AssetImport::ImportLimits& limits = {}, const std::filesystem::path& projectRoot = {}, std::stop_token cancellation = {});
        [[nodiscard]] static AssetImport::ImportResult<AssetImport::CIRDocument> ImportCIR(
            const std::filesystem::path& relativePath, const std::filesystem::path& projectRoot,
            const AssetImport::ImportLimits& limits = {}, std::stop_token cancellation = {});
        [[nodiscard]] static std::shared_ptr<MeshAsset> ImportNativeMesh(const std::filesystem::path& path, const AssetImport::ImportLimits& limits = {});
        [[nodiscard]] static std::shared_ptr<TextureAsset> ImportTexture(const std::filesystem::path& path, const AssetImport::ImportLimits& limits = {});
        [[nodiscard]] static std::shared_ptr<MaterialLibrary> ImportMtlLibrary(
            const std::filesystem::path& path, const AssetImport::ImportLimits& limits = {});
        [[nodiscard]] static std::shared_ptr<MaterialDefinition> ImportMtl(
            const std::filesystem::path& path, const std::string& materialName = {});

    private:
        const AssetRegistry& m_registry;
        Core::ResourceManager& m_resources;
        std::filesystem::path m_projectRoot;
    };
}
