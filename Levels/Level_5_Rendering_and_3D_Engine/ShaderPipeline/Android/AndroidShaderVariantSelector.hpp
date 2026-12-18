#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <string_view>

namespace GPlatform::Renderer::Shaders::Android {

enum class ShaderBackend : std::uint8_t { Vulkan, OpenGLES };

enum class ShaderSelectionError : std::uint8_t {
    None,
    EmptyCandidateSet,
    InvalidDescriptor,
    BackendMismatch,
    UnsupportedTarget,
    DeviceApiTooOld,
    ShaderAbiMismatch,
    InterfaceHashMismatch,
    MissingCapability
};

struct ShaderVariantDescriptor {
    std::string_view id;
    ShaderBackend backend{ShaderBackend::Vulkan};
    std::string_view targetEnvironment;
    std::string_view spirvVersion;
    std::string_view languageVersion;
    std::string_view stage;
    std::string_view entryPoint;
    std::string_view engineShaderAbiVersion;
    std::string_view interfaceHash;
    std::span<const std::string_view> requiredCapabilities;
};

struct ShaderDeviceProfile {
    ShaderBackend backend{ShaderBackend::Vulkan};
    std::uint32_t apiMajor{0};
    std::uint32_t apiMinor{0};
    std::string_view engineShaderAbiVersion;
    std::string_view interfaceHash;
    std::span<const std::string_view> capabilities;
};

struct ShaderSelectionResult {
    const ShaderVariantDescriptor* variant{nullptr};
    ShaderSelectionError error{ShaderSelectionError::None};
};

[[nodiscard]] inline bool IsSha256Hex(std::string_view value) noexcept {
    if (value.size() != 64) return false;
    return std::all_of(value.begin(), value.end(), [](char c) noexcept {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

[[nodiscard]] inline bool IsIdentifier(std::string_view value) noexcept {
    if (value.empty()) return false;
    const auto first = value.front();
    if (!((first >= 'A' && first <= 'Z') || (first >= 'a' && first <= 'z') || first == '_')) return false;
    return std::all_of(value.begin() + 1, value.end(), [](char c) noexcept {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
               (c >= '0' && c <= '9') || c == '_';
    });
}

[[nodiscard]] inline bool IsStableShaderId(std::string_view value) noexcept {
    if (value.empty() || value == "." || value == "..") return false;
    return std::all_of(value.begin(), value.end(), [](char c) noexcept {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
               (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
    });
}

[[nodiscard]] inline bool HasCapability(const ShaderDeviceProfile& device,
                                        std::string_view capability) noexcept {
    return std::find(device.capabilities.begin(), device.capabilities.end(), capability) !=
           device.capabilities.end();
}

[[nodiscard]] inline ShaderSelectionError CheckShaderVariant(
    const ShaderVariantDescriptor& shader, const ShaderDeviceProfile& device) noexcept {
    if (!IsStableShaderId(shader.id) || shader.stage.empty() || !IsIdentifier(shader.entryPoint) ||
        shader.engineShaderAbiVersion.empty() || device.engineShaderAbiVersion.empty() ||
        !IsSha256Hex(shader.interfaceHash) || !IsSha256Hex(device.interfaceHash)) {
        return ShaderSelectionError::InvalidDescriptor;
    }
    if (shader.backend != device.backend) return ShaderSelectionError::BackendMismatch;
    if (shader.engineShaderAbiVersion != device.engineShaderAbiVersion) {
        return ShaderSelectionError::ShaderAbiMismatch;
    }
    if (shader.interfaceHash != device.interfaceHash) {
        return ShaderSelectionError::InterfaceHashMismatch;
    }

    if (shader.backend == ShaderBackend::Vulkan) {
        std::uint32_t targetMinor = 0;
        std::uint32_t maxSpirvMinor = 0;
        if (shader.targetEnvironment == "vulkan1.0") {
            targetMinor = 0; maxSpirvMinor = 0;
        } else if (shader.targetEnvironment == "vulkan1.1") {
            targetMinor = 1; maxSpirvMinor = 3;
        } else if (shader.targetEnvironment == "vulkan1.2") {
            targetMinor = 2; maxSpirvMinor = 5;
        } else if (shader.targetEnvironment == "vulkan1.3") {
            targetMinor = 3; maxSpirvMinor = 6;
        } else {
            return ShaderSelectionError::UnsupportedTarget;
        }
        if (device.apiMajor < 1 || (device.apiMajor == 1 && device.apiMinor < targetMinor)) {
            return ShaderSelectionError::DeviceApiTooOld;
        }
        if (shader.spirvVersion.empty() ||
            (shader.spirvVersion != "spv1.0" && shader.spirvVersion != "spv1.3" &&
             shader.spirvVersion != "spv1.4" && shader.spirvVersion != "spv1.5" &&
             shader.spirvVersion != "spv1.6")) {
            return ShaderSelectionError::UnsupportedTarget;
        }
        const auto version = shader.spirvVersion;
        const std::uint32_t spirvMinor = version == "spv1.0" ? 0 :
            version == "spv1.3" ? 3 : version == "spv1.4" ? 4 :
            version == "spv1.5" ? 5 : 6;
        if (spirvMinor > maxSpirvMinor) return ShaderSelectionError::UnsupportedTarget;
        if (shader.stage != "vert" && shader.stage != "frag" && shader.stage != "comp" &&
            shader.stage != "geom" && shader.stage != "tesc" && shader.stage != "tese" &&
            shader.stage != "mesh" && shader.stage != "task") {
            return ShaderSelectionError::InvalidDescriptor;
        }
    } else {
        if (shader.targetEnvironment != "opengles3.0" || shader.languageVersion != "300 es") {
            return ShaderSelectionError::UnsupportedTarget;
        }
        if (device.apiMajor < 3 || (device.apiMajor == 3 && device.apiMinor < 0)) {
            return ShaderSelectionError::DeviceApiTooOld;
        }
        if (shader.stage != "vert" && shader.stage != "frag") {
            return ShaderSelectionError::InvalidDescriptor;
        }
        if (shader.entryPoint != "main" || !shader.spirvVersion.empty()) {
            return ShaderSelectionError::InvalidDescriptor;
        }
    }

    for (const auto capability : shader.requiredCapabilities) {
        if (capability.empty() || !HasCapability(device, capability)) {
            return ShaderSelectionError::MissingCapability;
        }
    }
    return ShaderSelectionError::None;
}

// Candidate order is policy-controlled by Level 5: put preferred variants first,
// followed by progressively less demanding, semantically compatible fallbacks.
[[nodiscard]] inline ShaderSelectionResult SelectShaderVariant(
    std::span<const ShaderVariantDescriptor> candidates,
    const ShaderDeviceProfile& device) noexcept {
    if (candidates.empty()) return {nullptr, ShaderSelectionError::EmptyCandidateSet};
    ShaderSelectionError lastError = ShaderSelectionError::InvalidDescriptor;
    for (const auto& candidate : candidates) {
        const auto error = CheckShaderVariant(candidate, device);
        if (error == ShaderSelectionError::None) return {&candidate, ShaderSelectionError::None};
        lastError = error;
    }
    return {nullptr, lastError};
}

} // namespace GPlatform::Renderer::Shaders::Android
