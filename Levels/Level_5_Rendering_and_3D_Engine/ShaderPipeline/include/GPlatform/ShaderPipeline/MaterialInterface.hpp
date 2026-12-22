#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace GPlatform::ShaderPipeline
{
    // Reflection contract consumed by MaterialSystem. The shader pipeline owns
    // reflection production; materials own value storage and validation.
    inline constexpr std::uint32_t MaterialLayoutAbiVersion = 1;

    enum class MaterialValueType : std::uint8_t
    {
        Float,
        Float2,
        Float3,
        Float4,
        UInt,
        UInt4
    };

    struct MaterialParameter
    {
        std::string_view name;
        MaterialValueType type = MaterialValueType::Float;
        std::uint32_t offset = 0;
        bool required = false;
    };

    struct MaterialInterface
    {
        std::uint32_t abiVersion = MaterialLayoutAbiVersion;
        std::uint32_t materialLayoutVersion = 1;
        std::vector<MaterialParameter> parameters;
    };
}
