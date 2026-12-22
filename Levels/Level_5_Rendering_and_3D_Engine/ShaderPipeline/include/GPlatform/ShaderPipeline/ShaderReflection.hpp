#pragma once

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace GPlatform::ShaderPipeline
{
    enum class ShaderValueType : std::uint8_t
    {
        Float, Float2, Float3, Float4, Int, UInt, UInt2, UInt3, UInt4
    };

    enum class DescriptorKind : std::uint8_t
    {
        UniformBuffer, StorageBuffer, SampledImage, StorageImage, Sampler, CombinedImageSampler
    };

    enum class ResourceFormat : std::uint16_t
    {
        Unknown, R8_UNorm, RG8_UNorm, RGBA8_UNorm, BGRA8_UNorm,
        R16_Float, RG16_Float, RGBA16_Float, R32_Float, RG32_Float,
        RGBA32_Float, R32_UInt, RG32_UInt, RGBA32_UInt, D16_UNorm,
        D24_UNorm_S8_UInt, D32_Float
    };

    enum class ShaderInterfaceError : std::uint8_t
    {
        None, ShaderAbiMismatch, MaterialAbiMismatch, MissingInput,
        UnexpectedInput, InputLocationMismatch, InputTypeMismatch,
        DuplicateInput, MissingDescriptor, UnexpectedDescriptor,
        DescriptorNameMismatch, DescriptorKindMismatch, DescriptorCountMismatch, DescriptorStageMismatch,
        DuplicateDescriptor, DuplicateUniform, MissingUniform, UnexpectedUniform,
        UniformTypeMismatch, UniformOffsetMismatch, UniformSizeMismatch,
        DuplicateResource, MissingResource, UnexpectedResource, ResourceFormatMismatch,
        UnsupportedDescriptorKind, UnsupportedResourceFormat,
        DescriptorSetLimitExceeded, DescriptorBindingLimitExceeded,
        InvalidReflection
    };

    struct ShaderVertexInput
    {
        std::string_view name;
        std::uint32_t location = 0;
        ShaderValueType type = ShaderValueType::Float;
    };

    struct ShaderDescriptorBinding
    {
        std::string_view name;
        std::uint32_t set = 0;
        std::uint32_t binding = 0;
        DescriptorKind kind = DescriptorKind::UniformBuffer;
        std::uint32_t count = 1;
        std::uint32_t stageMask = 0;
    };

    struct ShaderUniformMember
    {
        std::string_view blockName;
        std::string_view name;
        ShaderValueType type = ShaderValueType::Float;
        std::uint32_t offset = 0;
        std::uint32_t size = 0;
    };

    struct ShaderResourceBinding
    {
        std::string_view name;
        std::uint32_t set = 0;
        std::uint32_t binding = 0;
        ResourceFormat format = ResourceFormat::Unknown;
    };

    struct ShaderReflection
    {
        std::uint32_t shaderAbiVersion = 0;
        std::uint32_t materialAbiVersion = 0;
        std::vector<ShaderVertexInput> inputs;
        std::vector<ShaderDescriptorBinding> descriptors;
        std::vector<ShaderUniformMember> uniforms;
        std::vector<ShaderResourceBinding> resources;
    };

    // Expected values are owned by the material/pipeline contract, not by a backend.
    struct MaterialShaderContract
    {
        std::uint32_t shaderAbiVersion = 1;
        std::uint32_t materialAbiVersion = 1;
        std::vector<ShaderVertexInput> inputs;
        std::vector<ShaderDescriptorBinding> descriptors;
        std::vector<ShaderUniformMember> uniforms;
        std::vector<ShaderResourceBinding> resources;
    };

    // A backend profile describes capabilities only. It does not redefine the
    // material ABI or silently coerce an incompatible reflected resource.
    struct ShaderBackendBindingProfile
    {
        std::string_view backendName;
        std::span<const DescriptorKind> supportedDescriptorKinds;
        std::span<const ResourceFormat> supportedResourceFormats;
        std::uint32_t maxDescriptorSets = 0;
        std::uint32_t maxBindingsPerSet = 0;
    };

    struct ShaderInterfaceDiagnostic
    {
        ShaderInterfaceError code = ShaderInterfaceError::None;
        std::string_view subject;
        std::string_view message;
    };

    struct ShaderInterfaceValidation
    {
        std::vector<ShaderInterfaceDiagnostic> diagnostics;
        [[nodiscard]] bool IsValid() const noexcept { return diagnostics.empty(); }
    };

    // Validates compiler-produced reflection against the material ABI and the
    // selected backend profile. Any diagnostic means binding/pipeline creation
    // must be rejected; no implicit format conversion or ABI reinterpretation occurs.
    [[nodiscard]] ShaderInterfaceValidation ValidateShaderReflection(
        const ShaderReflection& reflection,
        const MaterialShaderContract& material,
        const ShaderBackendBindingProfile& backend);
}
