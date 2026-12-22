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

} // namespace GPlatform::Audio::Detail
