#pragma once

#include "GPlatform/ShaderPipeline/MaterialInterface.hpp"
#include "GPlatform/ShaderPipeline/ShaderReflection.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace GPlatform::Materials
{
    inline constexpr std::uint32_t MaterialGpuLayoutVersion = 1;

    enum class AlphaMode : std::uint32_t { Opaque = 0, Mask = 1, Blend = 2 };

    struct MaterialProperties
    {
        std::array<float, 4> baseColor{1.0f, 1.0f, 1.0f, 1.0f};
        std::array<float, 3> emissive{0.0f, 0.0f, 0.0f};
        float metallic = 0.0f;
        float roughness = 1.0f;
        float ambientOcclusion = 1.0f;
        float normalScale = 1.0f;
        float alphaCutoff = 0.5f;
        AlphaMode alphaMode = AlphaMode::Opaque;
        bool doubleSided = false;
        bool unlit = false;
    };

    // Four 16-byte registers. This is the canonical CPU-to-GPU material ABI;
    // backends upload these bytes without depending on MaterialProperties layout.
    struct alignas(16) GpuMaterial
    {
        std::array<float, 4> baseColor;
        std::array<float, 4> emissiveMetallic;
        std::array<float, 4> surface; // roughness, AO, normal scale, alpha cutoff
        std::array<std::uint32_t, 4> metadata; // layout version, flags, alpha mode, reserved
    };

    static_assert(sizeof(GpuMaterial) == 64);
    static_assert(alignof(GpuMaterial) == 16);

    enum MaterialFlags : std::uint32_t
    {
        DoubleSided = 1u << 0,
        Unlit = 1u << 1
    };

    struct Material
    {
        std::uint64_t id = 0;
        std::string name;
        MaterialProperties properties;
        std::uint64_t revision = 1;
    };

    enum class MaterialError
    {
        None,
        InvalidId,
        InvalidName,
        InvalidValue,
        UnsupportedLayoutVersion,
        MissingRequiredParameter,
        ParameterTypeMismatch,
        ParameterOffsetMismatch
    };

    struct MaterialResult
    {
        MaterialError error = MaterialError::None;
        std::string message;
        [[nodiscard]] explicit operator bool() const noexcept { return error == MaterialError::None; }
    };

    [[nodiscard]] inline bool IsFinite(const MaterialProperties& p) noexcept
    {
        for (float value : p.baseColor) if (!std::isfinite(value)) return false;
        for (float value : p.emissive) if (!std::isfinite(value)) return false;
        return std::isfinite(p.metallic) && std::isfinite(p.roughness) &&
            std::isfinite(p.ambientOcclusion) && std::isfinite(p.normalScale) &&
            std::isfinite(p.alphaCutoff);
    }

    [[nodiscard]] inline bool IsValid(const MaterialProperties& p) noexcept
    {
        return IsFinite(p) &&
            std::all_of(p.baseColor.begin(), p.baseColor.end(), [](float v) { return v >= 0.0f && v <= 1.0f; }) &&
            std::all_of(p.emissive.begin(), p.emissive.end(), [](float v) { return v >= 0.0f; }) &&
            p.metallic >= 0.0f && p.metallic <= 1.0f &&
            p.roughness >= 0.0f && p.roughness <= 1.0f &&
            p.ambientOcclusion >= 0.0f && p.ambientOcclusion <= 1.0f &&
            p.normalScale >= 0.0f && p.alphaCutoff >= 0.0f && p.alphaCutoff <= 1.0f &&
            static_cast<std::uint32_t>(p.alphaMode) <= static_cast<std::uint32_t>(AlphaMode::Blend);
    }

    [[nodiscard]] inline GpuMaterial PackGpuMaterial(const MaterialProperties& p) noexcept
    {
        return {
            p.baseColor,
            {p.emissive[0], p.emissive[1], p.emissive[2], p.metallic},
            {p.roughness, p.ambientOcclusion, p.normalScale, p.alphaCutoff},
            {MaterialGpuLayoutVersion,
             (p.doubleSided ? DoubleSided : 0u) | (p.unlit ? Unlit : 0u),
             static_cast<std::uint32_t>(p.alphaMode), 0u}
        };
    }

    class MaterialSystem final
    {
    public:
        [[nodiscard]] MaterialResult Create(std::uint64_t id, std::string name,
                                             const MaterialProperties& properties)
        {
            if (id == 0) return {MaterialError::InvalidId, "Material id must be non-zero."};
            if (name.empty()) return {MaterialError::InvalidName, "Material name must not be empty."};
            if (!IsValid(properties)) return {MaterialError::InvalidValue, "PBR properties are non-finite or outside their supported ranges."};
            if (materials_.contains(id)) return {MaterialError::InvalidId, "Material id already exists."};
            materials_.emplace(id, Material{id, std::move(name), properties, 1});
            return {};
        }

        [[nodiscard]] MaterialResult Update(std::uint64_t id, const MaterialProperties& properties)
        {
            if (!IsValid(properties)) return {MaterialError::InvalidValue, "PBR properties are non-finite or outside their supported ranges."};
            auto it = materials_.find(id);
            if (it == materials_.end()) return {MaterialError::InvalidId, "Material id was not found."};
            it->second.properties = properties;
            ++it->second.revision;
            return {};
        }

        [[nodiscard]] const Material* Find(std::uint64_t id) const noexcept
        {
            const auto it = materials_.find(id);
            return it == materials_.end() ? nullptr : &it->second;
        }

        [[nodiscard]] MaterialResult BuildGpuMaterial(std::uint64_t id, GpuMaterial& output) const
        {
            const auto* material = Find(id);
            if (material == nullptr) return {MaterialError::InvalidId, "Material id was not found."};
            output = PackGpuMaterial(material->properties);
            return {};
        }

        [[nodiscard]] MaterialResult ValidateShaderInterface(
            const ShaderPipeline::MaterialInterface& interface) const
        {
            if (interface.abiVersion != ShaderPipeline::MaterialLayoutAbiVersion ||
                interface.materialLayoutVersion != MaterialGpuLayoutVersion)
                return {MaterialError::UnsupportedLayoutVersion, "Shader and GPU material ABI versions do not match."};

            struct Expected { std::string_view name; ShaderPipeline::MaterialValueType type; std::uint32_t offset; };
            constexpr Expected expected[] = {
                {"baseColor", ShaderPipeline::MaterialValueType::Float4, 0},
                {"emissiveMetallic", ShaderPipeline::MaterialValueType::Float4, 16},
                {"surface", ShaderPipeline::MaterialValueType::Float4, 32},
                {"metadata", ShaderPipeline::MaterialValueType::UInt4, 48}
            };
            for (const auto& e : expected)
            {
                const auto it = std::find_if(interface.parameters.begin(), interface.parameters.end(),
                    [&](const auto& p) { return p.name == e.name; });
                if (it == interface.parameters.end())
                    return {MaterialError::MissingRequiredParameter, "Shader reflection is missing a required material parameter."};
                if (it->type != e.type)
                    return {MaterialError::ParameterTypeMismatch, "Shader material parameter type does not match the GPU ABI."};
                if (it->offset != e.offset)
                    return {MaterialError::ParameterOffsetMismatch, "Shader material parameter offset does not match the GPU ABI."};
            }
            return {};
        }

        [[nodiscard]] ShaderPipeline::ShaderInterfaceValidation ValidateShaderBindings(
            const ShaderPipeline::ShaderReflection& reflection,
            const ShaderPipeline::MaterialShaderContract& contract,
            const ShaderPipeline::ShaderBackendBindingProfile& backend) const
        {
            return ShaderPipeline::ValidateShaderReflection(reflection, contract, backend);
        }

        [[nodiscard]] std::size_t Size() const noexcept { return materials_.size(); }

    private:
        std::unordered_map<std::uint64_t, Material> materials_;
    };
}
