#pragma once

#include <cstdint>

namespace Engine {

// Public source/API version. Bump MAJOR for breaking API changes, MINOR for
// backward-compatible additions, and PATCH for compatible fixes.
struct EngineApiVersion {
    std::uint32_t major{};
    std::uint32_t minor{};
    std::uint32_t patch{};
};

inline constexpr EngineApiVersion kEngineApiVersion{0, 2, 0};

struct EngineApiVersionRange {
    EngineApiVersion minimum_inclusive{};
    EngineApiVersion maximum_exclusive{};
};

enum class EngineApiCompatibility : std::uint8_t {
    Compatible,
    InvalidRange,
    MajorMismatch,
    ProviderTooOld,
    ProviderOutsideRange
};

[[nodiscard]] constexpr bool engine_api_version_less(
    EngineApiVersion lhs, EngineApiVersion rhs) noexcept {
    if (lhs.major != rhs.major) return lhs.major < rhs.major;
    if (lhs.minor != rhs.minor) return lhs.minor < rhs.minor;
    return lhs.patch < rhs.patch;
}

[[nodiscard]] constexpr bool engine_api_version_range_valid(
    const EngineApiVersionRange& range) noexcept {
    return range.minimum_inclusive.major == range.maximum_exclusive.major &&
           engine_api_version_less(range.minimum_inclusive,
                                   range.maximum_exclusive);
}

// The provider is accepted only inside the consumer's explicitly declared
// half-open range. This is a source/API contract, not a C++ binary ABI test.
[[nodiscard]] constexpr EngineApiCompatibility evaluate_engine_api_compatibility(
    EngineApiVersion provider, const EngineApiVersionRange& consumer) noexcept {
    if (!engine_api_version_range_valid(consumer))
        return EngineApiCompatibility::InvalidRange;
    if (provider.major != consumer.minimum_inclusive.major)
        return EngineApiCompatibility::MajorMismatch;
    if (engine_api_version_less(provider, consumer.minimum_inclusive))
        return EngineApiCompatibility::ProviderTooOld;
    if (!engine_api_version_less(provider, consumer.maximum_exclusive))
        return EngineApiCompatibility::ProviderOutsideRange;
    return EngineApiCompatibility::Compatible;
}

} // namespace Engine
