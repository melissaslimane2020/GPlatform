#pragma once

#include <atomic>
#include <cstdint>
#include <limits>

namespace GPlatform::Audio::Detail {

// Allocates a monotonically increasing, non-zero identity from an atomic counter.
// Zero is the permanent exhausted sentinel. In particular, UINT64_MAX is issued
// at most once and is followed by exhaustion, never by wraparound to an old ID.
// This helper is shared by runtime identity allocators and deterministic boundary tests.
template <typename AtomicUInt64>
[[nodiscard]] inline std::uint64_t AllocateMonotonicAudioIdentity(
    AtomicUInt64& nextIdentity) noexcept {
    std::uint64_t candidate = nextIdentity.load(std::memory_order_relaxed);
    while (candidate != 0) {
        const std::uint64_t successor =
            candidate == (std::numeric_limits<std::uint64_t>::max)()
                ? 0
                : candidate + 1;
        if (nextIdentity.compare_exchange_weak(
                candidate, successor,
                std::memory_order_relaxed,
                std::memory_order_relaxed)) {
            return candidate;
        }
    }
    return 0;
}

// Non-atomic form for counters protected by the owning engine mutex.
// The caller must serialize access to this overload.
[[nodiscard]] inline std::uint64_t AllocateMonotonicAudioIdentity(
    std::uint64_t& nextIdentity) noexcept {
    if (nextIdentity == 0) return 0;
    const std::uint64_t allocated = nextIdentity;
    nextIdentity = allocated == (std::numeric_limits<std::uint64_t>::max)()
        ? 0
        : allocated + 1;
    return allocated;
}

} // namespace GPlatform::Audio::Detail
