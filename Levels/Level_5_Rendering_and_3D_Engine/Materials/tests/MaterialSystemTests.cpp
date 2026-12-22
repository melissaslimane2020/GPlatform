#include "GPlatform/Materials/MaterialSystem.hpp"

#include <cassert>
#include <cmath>
#include <cstddef>
#include <limits>

using namespace GPlatform::Materials;

int main()
{
    MaterialSystem system;
    MaterialProperties p;
    p.baseColor = {0.2f, 0.4f, 0.6f, 1.0f};
    p.emissive = {1.0f, 0.25f, 0.0f};
    p.metallic = 0.75f;
    p.roughness = 0.3f;
    p.ambientOcclusion = 0.8f;
    p.normalScale = 1.5f;
    p.alphaCutoff = 0.4f;
    p.alphaMode = AlphaMode::Mask;
    p.doubleSided = true;

    assert(system.Create(7, "PBR test", p));
    assert(system.Size() == 1);
    GpuMaterial gpu{};
    assert(system.BuildGpuMaterial(7, gpu));
    assert(gpu.baseColor[1] == 0.4f);
    assert(gpu.emissiveMetallic[0] == 1.0f);
    assert(gpu.emissiveMetallic[3] == 0.75f);
    assert(gpu.surface[0] == 0.3f && gpu.surface[1] == 0.8f);
    assert(gpu.metadata[0] == MaterialGpuLayoutVersion);
    assert((gpu.metadata[1] & DoubleSided) != 0);
    assert(gpu.metadata[2] == static_cast<std::uint32_t>(AlphaMode::Mask));

    auto updated = p;
    updated.metallic = 0.1f;
    assert(system.Update(7, updated));
    assert(system.Find(7)->revision == 2);
    assert(system.Find(7)->properties.metallic == 0.1f);

    auto invalid = p;
    invalid.roughness = std::numeric_limits<float>::quiet_NaN();
    assert(!system.Update(7, invalid));
    assert(system.Find(7)->properties.metallic == 0.1f);

    GPlatform::ShaderPipeline::MaterialInterface shader;
    shader.parameters = {
        {"baseColor", GPlatform::ShaderPipeline::MaterialValueType::Float4, 0, true},
        {"emissiveMetallic", GPlatform::ShaderPipeline::MaterialValueType::Float4, 16, true},
        {"surface", GPlatform::ShaderPipeline::MaterialValueType::Float4, 32, true},
        {"metadata", GPlatform::ShaderPipeline::MaterialValueType::UInt4, 48, true}
    };
    assert(system.ValidateShaderInterface(shader));
    shader.parameters[2].offset = 36;
    assert(system.ValidateShaderInterface(shader).error == MaterialError::ParameterOffsetMismatch);
    shader.materialLayoutVersion = 99;
    assert(system.ValidateShaderInterface(shader).error == MaterialError::UnsupportedLayoutVersion);
    assert(!system.BuildGpuMaterial(999, gpu));
    assert(!system.Create(0, "invalid", p));
    assert(!system.Create(7, "duplicate", p));
    return 0;
}
