#include "GPlatform/Project/MaterialCooking/MaterialCooker.hpp"

#include <cassert>
#include <cmath>
#include <string>

using namespace GPlatform::Project::MaterialCooking;
using GPlatform::Project::AssetImport::CIRPBRMaterial;

int main()
{
    CIRPBRMaterial source;
    source.name = "PaintedMetal";
    source.baseColor = {0.2f, 0.4f, 0.6f, 0.8f};
    source.emissive = {0.1f, 0.2f, 0.3f};
    source.metallic = 0.85f;
    source.roughness = 0.27f;
    source.opacity = 0.75f;
    source.alphaCutoff = 0.42f;
    source.doubleSided = true;
    source.baseColorTexture = "Textures/albedo.png";
    source.metallicRoughnessTexture = "Textures/orm.png";
    source.normalTexture = "Textures/normal.png";
    source.occlusionTexture = "Textures/occlusion.png";
    source.emissiveTexture = "Textures/emissive.png";

    MaterialCookOptions options;
    options.alphaMode = MaterialAlphaMode::Mask;
    options.defaultUvSet = 1;
    std::string error;
    const auto cooked = MaterialCooker::Cook(source, options, &error);
    assert(cooked && error.empty());
    assert(cooked->textures.size() == 5);
    assert(cooked->alphaMode == MaterialAlphaMode::Mask);
    assert(cooked->textures[0].colorSpace == TextureColorSpace::SRGB);
    assert(cooked->textures[1].colorSpace == TextureColorSpace::Linear);
    assert(cooked->textures[4].colorSpace == TextureColorSpace::SRGB);
    assert(cooked->textures[2].uvSet == 1);

    const auto encoded = MaterialCooker::Serialize(*cooked, &error);
    assert(encoded && error.empty());
    const auto decoded = MaterialCooker::Deserialize(*encoded, &error);
    assert(decoded && error.empty());
    assert(decoded->name == source.name);
    assert(decoded->baseColor == source.baseColor);
    assert(decoded->emissive[2] == source.emissive.z);
    assert(std::abs(decoded->metallic - source.metallic) < 0.00001f);
    assert(std::abs(decoded->roughness - source.roughness) < 0.00001f);
    assert(decoded->alphaMode == MaterialAlphaMode::Mask);
    assert(decoded->textures.size() == 5);
    assert(decoded->textures[3].assetReference == source.occlusionTexture);

    source.metallic = 1.5f;
    assert(!MaterialCooker::Cook(source, options, &error));
    assert(!error.empty());

    auto invalid = *cooked;
    invalid.textures[0].assetReference.clear();
    assert(!MaterialCooker::Serialize(invalid, &error));
    assert(!MaterialCooker::Deserialize("{not-json", &error));
    return 0;
}
