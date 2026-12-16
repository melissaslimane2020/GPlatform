#pragma once

#include <cstddef>
#include <cstdint>

namespace GPlatform::Audio::Testing {

// Tracks allocations made through miniaudio's MA_MALLOC/MA_REALLOC/MA_FREE
// hooks in AudioEngine.cpp. Tracking is process-wide so device callback threads
// are included; enable/disable only from a test control thread.
void BeginMiniaudioAllocatorTracking() noexcept;
void EndMiniaudioAllocatorTracking() noexcept;
[[nodiscard]] std::uint64_t MiniaudioAllocationCount() noexcept;
[[nodiscard]] std::uint64_t MiniaudioReallocationCount() noexcept;
[[nodiscard]] std::uint64_t MiniaudioDeallocationCount() noexcept;

} // namespace GPlatform::Audio::Testing
