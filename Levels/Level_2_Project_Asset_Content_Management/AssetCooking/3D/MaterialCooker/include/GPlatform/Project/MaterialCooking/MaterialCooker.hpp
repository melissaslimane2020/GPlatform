#pragma once

#include "GPlatform/Project/AssetImport/CIR.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace GPlatform::Project::MaterialCooking
{
    enum class MaterialAlphaMode : std::uint8_t { Opaque, Mask, Blend };
    enum class TextureSemantic : std::uint8_t { BaseColor, MetallicRoughness, Normal, Occlusion, Emissive };
    enum class TextureColorSpace : std::uint8_t { Linear, SRGB };

    struct MaterialTextureReference
    {
        TextureSemantic semantic = TextureSemantic::BaseColor;
        std::string assetReference;
        TextureColorSpace colorSpace = TextureColorSpace::Linear;
        std::uint32_t uvSet = 0;
        float strength = 1.0f;
    };

    struct MaterialArtifact
    {
        static constexpr std::uint32_t CurrentSchemaVersion = 1;
        std::uint32_t schemaVersion = CurrentSchemaVersion;
        std::string name;
        std::array<float, 4> baseColor{1.0f, 1.0f, 1.0f, 1.0f};
        std::array<float, 3> emissive{0.0f, 0.0f, 0.0f};
        float metallic = 0.0f;
        float roughness = 1.0f;
        float opacity = 1.0f;
        float alphaCutoff = 0.5f;
        MaterialAlphaMode alphaMode = MaterialAlphaMode::Opaque;
        bool doubleSided = false;
        std::vector<MaterialTextureReference> textures;
    };

    struct MaterialCookOptions
    {
        // Import formats such as glTF carry alpha mode explicitly, while the
        // current CIR contract exposes opacity/cutoff only. Callers may supply
        // the source mode without losing it during cooking.
        std::optional<MaterialAlphaMode> alphaMode;
        std::uint32_t defaultUvSet = 0;
    };

    class MaterialCooker final
    {
    public:
        [[nodiscard]] static std::optional<MaterialArtifact> Cook(
            const AssetImport::CIRPBRMaterial& source,
            const MaterialCookOptions& options = {},
            std::string* error = nullptr);

        [[nodiscard]] static std::optional<std::string> Serialize(
            const MaterialArtifact& artifact, std::string* error = nullptr);

        [[nodiscard]] static std::optional<MaterialArtifact> Deserialize(
            std::string_view json, std::string* error = nullptr);
    };
}
