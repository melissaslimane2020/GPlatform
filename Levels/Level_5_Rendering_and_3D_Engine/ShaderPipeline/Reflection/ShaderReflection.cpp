#include "GPlatform/ShaderPipeline/ShaderReflection.hpp"

#include <algorithm>
#include <cstddef>
#include <string_view>

namespace GPlatform::ShaderPipeline
{
namespace
{
    void Add(ShaderInterfaceValidation& result, ShaderInterfaceError code,
             std::string_view subject, std::string_view message)
    {
        result.diagnostics.push_back({code, subject, message});
    }

    bool Supports(std::span<const DescriptorKind> values, DescriptorKind value)
    {
        return std::find(values.begin(), values.end(), value) != values.end();
    }

    bool Supports(std::span<const ResourceFormat> values, ResourceFormat value)
    {
        return value != ResourceFormat::Unknown &&
            std::find(values.begin(), values.end(), value) != values.end();
    }

    bool SameBinding(const ShaderDescriptorBinding& a, const ShaderDescriptorBinding& b)
    {
        return a.set == b.set && a.binding == b.binding;
    }
}

ShaderInterfaceValidation ValidateShaderReflection(
    const ShaderReflection& reflection,
    const MaterialShaderContract& material,
    const ShaderBackendBindingProfile& backend)
{
    ShaderInterfaceValidation result;

    if (reflection.shaderAbiVersion == 0 || material.shaderAbiVersion == 0 ||
        backend.backendName.empty())
        Add(result, ShaderInterfaceError::InvalidReflection, "shader",
            "Shader ABI version and backend identity must be declared.");

    if (reflection.shaderAbiVersion != material.shaderAbiVersion)
        Add(result, ShaderInterfaceError::ShaderAbiMismatch, "shaderAbiVersion",
            "Reflected shader ABI version does not match the material contract.");

    if (reflection.materialAbiVersion != material.materialAbiVersion)
        Add(result, ShaderInterfaceError::MaterialAbiMismatch, "materialAbiVersion",
            "Reflected material ABI version does not match the GPU material layout.");

    for (std::size_t i = 0; i < reflection.inputs.size(); ++i)
    {
        const auto& actual = reflection.inputs[i];
        for (std::size_t j = i + 1; j < reflection.inputs.size(); ++j)
            if (actual.location == reflection.inputs[j].location ||
                actual.name == reflection.inputs[j].name)
                Add(result, ShaderInterfaceError::DuplicateInput, actual.name,
                    "Reflected vertex input name or location is duplicated.");

        const auto expected = std::find_if(material.inputs.begin(), material.inputs.end(),
            [&](const auto& item) { return item.name == actual.name; });
        if (expected == material.inputs.end())
        {
            Add(result, ShaderInterfaceError::UnexpectedInput, actual.name,
                "Shader exposes a vertex input not declared by the material contract.");
            continue;
        }
        if (actual.location != expected->location)
            Add(result, ShaderInterfaceError::InputLocationMismatch, actual.name,
                "Vertex input location differs from the material contract.");
        if (actual.type != expected->type)
            Add(result, ShaderInterfaceError::InputTypeMismatch, actual.name,
                "Vertex input type differs from the material contract.");
    }
    for (const auto& expected : material.inputs)
        if (std::none_of(reflection.inputs.begin(), reflection.inputs.end(),
                [&](const auto& actual) { return actual.name == expected.name; }))
            Add(result, ShaderInterfaceError::MissingInput, expected.name,
                "A required material vertex input is absent from shader reflection.");

    for (std::size_t i = 0; i < reflection.descriptors.size(); ++i)
    {
        const auto& actual = reflection.descriptors[i];
        for (std::size_t j = i + 1; j < reflection.descriptors.size(); ++j)
            if (SameBinding(actual, reflection.descriptors[j]))
                Add(result, ShaderInterfaceError::DuplicateDescriptor, actual.name,
                    "Descriptor set and binding are duplicated in shader reflection.");

        if (actual.count == 0 || actual.stageMask == 0)
            Add(result, ShaderInterfaceError::InvalidReflection, actual.name,
                "Descriptor count and stage visibility must be non-zero.");

        if (actual.set >= backend.maxDescriptorSets)
            Add(result, ShaderInterfaceError::DescriptorSetLimitExceeded, actual.name,
                "Descriptor set index exceeds the selected backend limit.");
        if (actual.binding >= backend.maxBindingsPerSet)
            Add(result, ShaderInterfaceError::DescriptorBindingLimitExceeded, actual.name,
                "Descriptor binding index exceeds the selected backend limit.");
        if (!Supports(backend.supportedDescriptorKinds, actual.kind))
            Add(result, ShaderInterfaceError::UnsupportedDescriptorKind, actual.name,
                "Descriptor kind is not supported by the selected backend.");

        const auto expected = std::find_if(material.descriptors.begin(), material.descriptors.end(),
            [&](const auto& item) { return SameBinding(item, actual); });
        if (expected == material.descriptors.end())
        {
            Add(result, ShaderInterfaceError::UnexpectedDescriptor, actual.name,
                "Shader exposes a descriptor absent from the material binding contract.");
            continue;
        }
        if (actual.name != expected->name)
            Add(result, ShaderInterfaceError::DescriptorNameMismatch, actual.name,
                "Descriptor name differs from the material binding contract.");
        if (actual.kind != expected->kind)
            Add(result, ShaderInterfaceError::DescriptorKindMismatch, actual.name,
                "Descriptor kind differs from the material binding contract.");
        if (actual.count != expected->count)
            Add(result, ShaderInterfaceError::DescriptorCountMismatch, actual.name,
                "Descriptor array count differs from the material binding contract.");
        if (actual.stageMask != expected->stageMask)
            Add(result, ShaderInterfaceError::DescriptorStageMismatch, actual.name,
                "Descriptor stage visibility differs from the material binding contract.");
    }
    for (const auto& expected : material.descriptors)
        if (std::none_of(reflection.descriptors.begin(), reflection.descriptors.end(),
                [&](const auto& actual) { return SameBinding(actual, expected); }))
            Add(result, ShaderInterfaceError::MissingDescriptor, expected.name,
                "A required material descriptor is absent from shader reflection.");

    for (std::size_t i = 0; i < reflection.uniforms.size(); ++i)
    {
        const auto& actual = reflection.uniforms[i];
        for (std::size_t j = i + 1; j < reflection.uniforms.size(); ++j)
            if (actual.blockName == reflection.uniforms[j].blockName &&
                actual.name == reflection.uniforms[j].name)
                Add(result, ShaderInterfaceError::DuplicateUniform, actual.name,
                    "Uniform member is duplicated in shader reflection.");
        const auto expected = std::find_if(material.uniforms.begin(), material.uniforms.end(),
            [&](const auto& item) {
                return item.blockName == actual.blockName && item.name == actual.name;
            });
        if (expected == material.uniforms.end())
        {
            Add(result, ShaderInterfaceError::UnexpectedUniform, actual.name,
                "Shader exposes a uniform member absent from the material contract.");
            continue;
        }
        if (actual.type != expected->type)
            Add(result, ShaderInterfaceError::UniformTypeMismatch, actual.name,
                "Uniform member type differs from the material contract.");
        if (actual.offset != expected->offset)
            Add(result, ShaderInterfaceError::UniformOffsetMismatch, actual.name,
                "Uniform member byte offset differs from the material contract.");
        if (actual.size != expected->size)
            Add(result, ShaderInterfaceError::UniformSizeMismatch, actual.name,
                "Uniform member byte size differs from the material contract.");
    }
    for (const auto& expected : material.uniforms)
        if (std::none_of(reflection.uniforms.begin(), reflection.uniforms.end(),
                [&](const auto& actual) {
                    return actual.blockName == expected.blockName && actual.name == expected.name;
                }))
            Add(result, ShaderInterfaceError::MissingUniform, expected.name,
                "A required material uniform member is absent from shader reflection.");

    for (std::size_t i = 0; i < reflection.resources.size(); ++i)
    {
        const auto& actual = reflection.resources[i];
        for (std::size_t j = i + 1; j < reflection.resources.size(); ++j)
            if (actual.set == reflection.resources[j].set &&
                actual.binding == reflection.resources[j].binding)
                Add(result, ShaderInterfaceError::DuplicateResource, actual.name,
                    "Resource set and binding are duplicated in shader reflection.");
        const auto expected = std::find_if(material.resources.begin(), material.resources.end(),
            [&](const auto& item) {
                return item.set == actual.set && item.binding == actual.binding;
            });
        if (expected == material.resources.end())
        {
            Add(result, ShaderInterfaceError::UnexpectedResource, actual.name,
                "Shader exposes a resource absent from the material contract.");
            continue;
        }
        if (actual.format != expected->format)
            Add(result, ShaderInterfaceError::ResourceFormatMismatch, actual.name,
                "Reflected resource format differs from the material contract.");
        if (!Supports(backend.supportedResourceFormats, actual.format))
            Add(result, ShaderInterfaceError::UnsupportedResourceFormat, actual.name,
                "Resource format is not supported by the selected backend.");
    }
    for (const auto& expected : material.resources)
        if (std::none_of(reflection.resources.begin(), reflection.resources.end(),
                [&](const auto& actual) {
                    return actual.set == expected.set && actual.binding == expected.binding;
                }))
            Add(result, ShaderInterfaceError::MissingResource, expected.name,
                "A required material resource is absent from shader reflection.");

    return result;
}
}
