#include "GPlatform/Timing/FrameTiming.hpp"

#include <Windows.h>
#include <limits>

namespace GPlatform::Timing
{
    bool MonotonicFrameClock::TryConvertCounterTo100ns(
        std::uint64_t counter, std::uint64_t frequency,
        std::uint64_t& time100ns) noexcept
    {
        if (frequency == 0)
            return false;

        const std::uint64_t wholeSeconds = counter / frequency;
        const std::uint64_t remainder = counter % frequency;
        if (wholeSeconds > (std::numeric_limits<std::uint64_t>::max)() / TimeUnitsPerSecond)
            return false;

        const std::uint64_t wholeTicks = wholeSeconds * TimeUnitsPerSecond;
        std::uint64_t fractionalTicks = 0;
        if (remainder <= (std::numeric_limits<std::uint64_t>::max)() / TimeUnitsPerSecond)
        {
            fractionalTicks = (remainder * TimeUnitsPerSecond) / frequency;
        }
        else
        {
            const long double scaled =
                (static_cast<long double>(remainder) * static_cast<long double>(TimeUnitsPerSecond)) /
                static_cast<long double>(frequency);
            if (scaled < 0.0L || scaled > static_cast<long double>((std::numeric_limits<std::uint64_t>::max)()))
                return false;
            fractionalTicks = static_cast<std::uint64_t>(scaled);
        }

        if (wholeTicks > (std::numeric_limits<std::uint64_t>::max)() - fractionalTicks)
            return false;
        time100ns = wholeTicks + fractionalTicks;
        return true;
    }

    bool MonotonicFrameClock::TryGetNow100ns(std::uint64_t& time100ns) noexcept
    {
        LARGE_INTEGER counter{};
        LARGE_INTEGER frequency{};
        if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0 ||
            !QueryPerformanceCounter(&counter) || counter.QuadPart < 0)
            return false;

        return TryConvertCounterTo100ns(
            static_cast<std::uint64_t>(counter.QuadPart),
            static_cast<std::uint64_t>(frequency.QuadPart),
            time100ns);
    }

    bool TryCalculateVideoFrameTiming(
        std::uint64_t monotonicNow100ns,
        std::uint64_t sessionStart100ns,
        std::uint32_t framesPerSecond,
        std::uint64_t previousSampleEnd100ns,
        std::uint64_t framesWritten,
        VideoFrameTiming& timing) noexcept
    {
        if (framesPerSecond == 0 || framesWritten == 0 || monotonicNow100ns < sessionStart100ns)
            return false;

        const std::uint64_t duration = TimeUnitsPerSecond / framesPerSecond;
        if (duration == 0)
            return false;

        const std::uint64_t elapsed = monotonicNow100ns - sessionStart100ns;
        const std::uint64_t sampleTime = elapsed > previousSampleEnd100ns
            ? elapsed : previousSampleEnd100ns;
        const std::uint64_t wholeSeconds = sampleTime / TimeUnitsPerSecond;
        const std::uint64_t remainder = sampleTime % TimeUnitsPerSecond;
        const std::uint64_t fractionalIntervals =
            (remainder * framesPerSecond) / TimeUnitsPerSecond;

        if (wholeSeconds > ((std::numeric_limits<std::uint64_t>::max)() - fractionalIntervals) /
            framesPerSecond)
            return false;

        const std::uint64_t elapsedIntervals = wholeSeconds * framesPerSecond + fractionalIntervals;
        timing.sampleTime100ns = sampleTime;
        timing.sampleDuration100ns = duration;
        timing.missedFrameIntervals = elapsedIntervals > framesWritten
            ? elapsedIntervals - framesWritten : 0;
        return true;
    }
}
