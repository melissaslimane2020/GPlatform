#include "GPlatform/ShaderPipeline/ShaderReflection.hpp"

#include <array>
#include <cassert>
#include <algorithm>
#include <cstdint>

using namespace GPlatform::ShaderPipeline;

int main()
{
    constexpr std::array descriptorKinds{
        DescriptorKind::UniformBuffer, DescriptorKind::SampledImage
    };
    constexpr std::array formats{
        ResourceFormat::RGBA8_UNorm, ResourceFormat::RGBA16_Float
    };
    const ShaderBackendBindingProfile backend{
        "Vulkan", descriptorKinds, formats, 4, 32
    };

    MaterialShaderContract contract;
    contract.shaderAbiVersion = 3;
    contract.materialAbiVersion = 2;
    contract.inputs = {
        {"position", 0, ShaderValueType::Float3},
        {"normal", 1, ShaderValueType::Float3}
    };
    contract.descriptors = {
        {"Material", 0, 0, DescriptorKind::UniformBuffer, 1, 0x3},
        {"albedoTexture", 1, 2, DescriptorKind::SampledImage, 1, 0x2}
    };
    contract.uniforms = {
        {"Material", "baseColor", ShaderValueType::Float4, 0, 16},
        {"Material", "roughness", ShaderValueType::Float, 16, 4}
    };
    contract.resources = {
        {"albedoTexture", 1, 2, ResourceFormat::RGBA8_UNorm}
    };

    ShaderReflection reflection;
    reflection.shaderAbiVersion = 3;
    reflection.materialAbiVersion = 2;
    reflection.inputs = contract.inputs;
    reflection.descriptors = contract.descriptors;
    reflection.uniforms = contract.uniforms;
    reflection.resources = contract.resources;

    auto valid = ValidateShaderReflection(reflection, contract, backend);
    assert(valid.IsValid());

    auto badInput = reflection;
    badInput.inputs[0].location = 4;
    auto inputResult = ValidateShaderReflection(badInput, contract, backend);
    assert(!inputResult.IsValid());
    assert(inputResult.diagnostics[0].code == ShaderInterfaceError::InputLocationMismatch);

    auto badUniform = reflection;
    badUniform.uniforms[0].offset = 8;
    auto uniformResult = ValidateShaderReflection(badUniform, contract, backend);
    assert(!uniformResult.IsValid());
    assert(uniformResult.diagnostics[0].code == ShaderInterfaceError::UniformOffsetMismatch);

    auto badDescriptor = reflection;
    badDescriptor.descriptors[0].kind = DescriptorKind::StorageBuffer;
    auto descriptorResult = ValidateShaderReflection(badDescriptor, contract, backend);
    assert(!descriptorResult.IsValid());
    assert(std::any_of(descriptorResult.diagnostics.begin(), descriptorResult.diagnostics.end(),
        [](const auto& diagnostic) {
            return diagnostic.code == ShaderInterfaceError::DescriptorKindMismatch;
        }));

    auto badFormat = reflection;
    badFormat.resources[0].format = ResourceFormat::RGBA16_Float;
    auto formatResult = ValidateShaderReflection(badFormat, contract, backend);
    assert(!formatResult.IsValid());
    assert(formatResult.diagnostics[0].code == ShaderInterfaceError::ResourceFormatMismatch);

    auto badAbi = reflection;
    badAbi.shaderAbiVersion = 99;
    auto abiResult = ValidateShaderReflection(badAbi, contract, backend);
    assert(!abiResult.IsValid());
    assert(abiResult.diagnostics[0].code == ShaderInterfaceError::ShaderAbiMismatch);

    auto missingInput = reflection;
    missingInput.inputs.pop_back();
    assert(!ValidateShaderReflection(missingInput, contract, backend).IsValid());

    auto unsupportedFormat = reflection;
    unsupportedFormat.resources[0].format = ResourceFormat::D32_Float;
    auto unsupportedResult = ValidateShaderReflection(unsupportedFormat, contract, backend);
    assert(!unsupportedResult.IsValid());
    assert(unsupportedResult.diagnostics[0].code == ShaderInterfaceError::ResourceFormatMismatch ||
           unsupportedResult.diagnostics[0].code == ShaderInterfaceError::UnsupportedResourceFormat);

    return 0;
}
