#pragma once
#include "Engine/Memory/MemoryTypes.hpp"
#include <atomic>
#include <compare>
#include <cstdint>
#include <limits>

namespace Engine {

// Process-unique registry identity. Zero is permanently reserved as invalid.
// Exhaustion is terminal rather than wrapping and reissuing an old identity.
inline std::uint64_t NextResourceRegistryId() noexcept {
    static std::atomic<std::uint64_t> next{1};
    auto candidate = next.load(std::memory_order_relaxed);
    while (candidate != 0) {
        const auto successor = candidate == std::numeric_limits<std::uint64_t>::max()
            ? 0
            : candidate + 1;
        if (next.compare_exchange_weak(candidate, successor,
                                        std::memory_order_relaxed,
                                        std::memory_order_relaxed)) {
            return candidate;
        }
    }
    return 0;
}

template<class T>
struct ResourceHandle final {
    std::uint32_t index{UINT32_MAX};
    ResourceGeneration generation{InvalidResourceGeneration};
    std::uint64_t registry_id{};

    explicit operator bool() const noexcept {
        return index != UINT32_MAX &&
               generation != InvalidResourceGeneration &&
               registry_id != 0;
    }

    auto operator<=>(const ResourceHandle&) const = default;
};

} // namespace Engine
