#include "GPlatform/Project/MaterialCooking/MaterialCooker.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <string>
#include <utility>

namespace GPlatform::Project::MaterialCooking
{
namespace
{
    using Json = nlohmann::json;

    void SetError(std::string* error, std::string message)
    {
        if (error) *error = std::move(message);
    }

    bool Finite(float value) { return std::isfinite(value); }
    bool Unit(float value) { return Finite(value) && value >= 0.0f && value <= 1.0f; }

    const char* ToString(MaterialAlphaMode value)
    {
        switch (value)
        {
        case MaterialAlphaMode::Opaque: return "OPAQUE";
        case MaterialAlphaMode::Mask: return "MASK";
        case MaterialAlphaMode::Blend: return "BLEND";
        }
        return "OPAQUE";
    }

    const char* ToString(TextureSemantic value)
    {
        switch (value)
        {
        case TextureSemantic::BaseColor: return "baseColor";
        case TextureSemantic::MetallicRoughness: return "metallicRoughness";
        case TextureSemantic::Normal: return "normal";
        case TextureSemantic::Occlusion: return "occlusion";
        case TextureSemantic::Emissive: return "emissive";
        }
        return "baseColor";
    }

    const char* ToString(TextureColorSpace value)
    {
        return value == TextureColorSpace::SRGB ? "sRGB" : "linear";
    }

    bool ParseAlpha(const std::string& value, MaterialAlphaMode& out)
    {
        if (value == "OPAQUE") out = MaterialAlphaMode::Opaque;
        else if (value == "MASK") out = MaterialAlphaMode::Mask;
        else if (value == "BLEND") out = MaterialAlphaMode::Blend;
        else return false;
        return true;
    }

    bool ParseSemantic(const std::string& value, TextureSemantic& out)
    {
        if (value == "baseColor") out = TextureSemantic::BaseColor;
        else if (value == "metallicRoughness") out = TextureSemantic::MetallicRoughness;
        else if (value == "normal") out = TextureSemantic::Normal;
        else if (value == "occlusion") out = TextureSemantic::Occlusion;
        else if (value == "emissive") out = TextureSemantic::Emissive;
        else return false;
        return true;
    }

    bool ParseColorSpace(const std::string& value, TextureColorSpace& out)
    {
        if (value == "linear") out = TextureColorSpace::Linear;
        else if (value == "sRGB") out = TextureColorSpace::SRGB;
        else return false;
        return true;
    }

    bool Validate(const MaterialArtifact& a, std::string* error)
    {
        if (a.schemaVersion != MaterialArtifact::CurrentSchemaVersion)
        {
            SetError(error, "Unsupported material artifact schema version.");
            return false;
        }
        for (float v : a.baseColor)
            if (!Unit(v)) { SetError(error, "Base color components must be finite and in [0, 1]."); return false; }
        for (float v : a.emissive)
            if (!Finite(v) || v < 0.0f) { SetError(error, "Emissive components must be finite and non-negative."); return false; }
        if (!Unit(a.metallic) || !Unit(a.roughness) || !Unit(a.opacity) || !Unit(a.alphaCutoff))
        {
            SetError(error, "Metallic, roughness, opacity and alpha cutoff must be finite and in [0, 1].");
            return false;
        }
        for (const auto& texture : a.textures)
        {
            if (texture.assetReference.empty() || texture.assetReference.find('\0') != std::string::npos)
            {
                SetError(error, "Texture references must be non-empty and contain no NUL bytes.");
                return false;
            }
            if (!Finite(texture.strength) || texture.strength < 0.0f)
            {
                SetError(error, "Texture strength must be finite and non-negative.");
                return false;
            }
        }
        return true;
    }

    void AddTexture(MaterialArtifact& target, TextureSemantic semantic,
                    const std::string& reference, TextureColorSpace colorSpace,
                    std::uint32_t uvSet)
    {
        if (!reference.empty())
            target.textures.push_back({semantic, reference, colorSpace, uvSet, 1.0f});
    }
}

std::optional<MaterialArtifact> MaterialCooker::Cook(
    const AssetImport::CIRPBRMaterial& source,
    const MaterialCookOptions& options,
    std::string* error)
{
    MaterialArtifact result;
    result.name = source.name;
    result.baseColor = source.baseColor;
    result.emissive = {source.emissive.x, source.emissive.y, source.emissive.z};
    result.metallic = source.metallic;
    result.roughness = source.roughness;
    result.opacity = source.opacity;
    result.alphaCutoff = source.alphaCutoff;
    result.alphaMode = options.alphaMode.value_or(
        source.opacity < 1.0f ? MaterialAlphaMode::Blend : MaterialAlphaMode::Opaque);
    result.doubleSided = source.doubleSided;

    // Color data is sampled in sRGB; scalar/vector data is sampled linearly.
    AddTexture(result, TextureSemantic::BaseColor, source.baseColorTexture,
               TextureColorSpace::SRGB, options.defaultUvSet);
    AddTexture(result, TextureSemantic::MetallicRoughness, source.metallicRoughnessTexture,
               TextureColorSpace::Linear, options.defaultUvSet);
    AddTexture(result, TextureSemantic::Normal, source.normalTexture,
               TextureColorSpace::Linear, options.defaultUvSet);
    AddTexture(result, TextureSemantic::Occlusion, source.occlusionTexture,
               TextureColorSpace::Linear, options.defaultUvSet);
    AddTexture(result, TextureSemantic::Emissive, source.emissiveTexture,
               TextureColorSpace::SRGB, options.defaultUvSet);

    if (!Validate(result, error)) return std::nullopt;
    return result;
}

std::optional<std::string> MaterialCooker::Serialize(
    const MaterialArtifact& artifact, std::string* error)
{
    if (!Validate(artifact, error)) return std::nullopt;
    try
    {
        Json textures = Json::array();
        for (const auto& texture : artifact.textures)
        {
            textures.push_back({
                {"semantic", ToString(texture.semantic)},
                {"assetReference", texture.assetReference},
                {"colorSpace", ToString(texture.colorSpace)},
                {"uvSet", texture.uvSet},
                {"strength", texture.strength}
            });
        }
        Json root = {
            {"format", "GPlatform.MaterialArtifact"},
            {"schemaVersion", artifact.schemaVersion},
            {"name", artifact.name},
            {"pbr", {
                {"baseColor", artifact.baseColor},
                {"metallic", artifact.metallic},
                {"roughness", artifact.roughness},
                {"normalTexture", nullptr},
                {"occlusionTexture", nullptr},
                {"emissive", artifact.emissive},
                {"opacity", artifact.opacity},
                {"alphaMode", ToString(artifact.alphaMode)},
                {"alphaCutoff", artifact.alphaCutoff},
                {"doubleSided", artifact.doubleSided}
            }},
            {"textures", std::move(textures)}
        };
        return root.dump(2) + "\n";
    }
    catch (const std::exception& e)
    {
        SetError(error, std::string("Material artifact serialization failed: ") + e.what());
        return std::nullopt;
    }
}

std::optional<MaterialArtifact> MaterialCooker::Deserialize(
    std::string_view json, std::string* error)
{
    try
    {
        const Json root = Json::parse(json.begin(), json.end());
        if (root.at("format") != "GPlatform.MaterialArtifact")
        {
            SetError(error, "Input is not a GPlatform material artifact.");
            return std::nullopt;
        }
        MaterialArtifact result;
        result.schemaVersion = root.at("schemaVersion").get<std::uint32_t>();
        result.name = root.at("name").get<std::string>();
        const auto& pbr = root.at("pbr");
        result.baseColor = pbr.at("baseColor").get<std::array<float, 4>>();
        result.emissive = pbr.at("emissive").get<std::array<float, 3>>();
        result.metallic = pbr.at("metallic").get<float>();
        result.roughness = pbr.at("roughness").get<float>();
        result.opacity = pbr.at("opacity").get<float>();
        result.alphaCutoff = pbr.at("alphaCutoff").get<float>();
        result.doubleSided = pbr.at("doubleSided").get<bool>();
        if (!ParseAlpha(pbr.at("alphaMode").get<std::string>(), result.alphaMode))
        {
            SetError(error, "Material artifact contains an unknown alpha mode.");
            return std::nullopt;
        }
        for (const auto& item : root.at("textures"))
        {
            MaterialTextureReference texture;
            if (!ParseSemantic(item.at("semantic").get<std::string>(), texture.semantic) ||
                !ParseColorSpace(item.at("colorSpace").get<std::string>(), texture.colorSpace))
            {
                SetError(error, "Material artifact contains an unknown texture semantic or color space.");
                return std::nullopt;
            }
            texture.assetReference = item.at("assetReference").get<std::string>();
            texture.uvSet = item.at("uvSet").get<std::uint32_t>();
            texture.strength = item.at("strength").get<float>();
            result.textures.push_back(std::move(texture));
        }
        if (!Validate(result, error)) return std::nullopt;
        return result;
    }
    catch (const std::exception& e)
    {
        SetError(error, std::string("Material artifact parsing failed: ") + e.what());
        return std::nullopt;
    }
}
}
