#pragma once

#include <cstdint>

namespace GPlatform::Timing
{
    inline constexpr std::uint64_t TimeUnitsPerSecond = 10'000'000ULL;

    struct VideoFrameTiming
    {
        std::uint64_t sampleTime100ns = 0;
        std::uint64_t sampleDuration100ns = 0;
        std::uint64_t missedFrameIntervals = 0;
    };

    // Converts QueryPerformanceCounter ticks into the shared 100-nanosecond
    // monotonic time domain used by both video frames and WASAPI timestamps.
    class MonotonicFrameClock final
    {
    public:
        [[nodiscard]] static bool TryConvertCounterTo100ns(
            std::uint64_t counter, std::uint64_t frequency,
            std::uint64_t& time100ns) noexcept;

        [[nodiscard]] static bool TryGetNow100ns(std::uint64_t& time100ns) noexcept;
    };

    // framesWritten includes the frame currently being timestamped. The
    // previous sample end is a lower bound, so output timestamps never regress.
    [[nodiscard]] bool TryCalculateVideoFrameTiming(
        std::uint64_t monotonicNow100ns,
        std::uint64_t sessionStart100ns,
        std::uint32_t framesPerSecond,
        std::uint64_t previousSampleEnd100ns,
        std::uint64_t framesWritten,
        VideoFrameTiming& timing) noexcept;
}
