#include "GPlatform/Timing/FrameTiming.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <limits>

namespace
{
    using GPlatform::Timing::TimeUnitsPerSecond;
    using GPlatform::Timing::TryCalculateVideoFrameTiming;
    using GPlatform::Timing::VideoFrameTiming;

    void CheckTimingProperties()
    {
        constexpr std::array<std::uint32_t, 9> rates{
            1, 2, 24, 30, 60, 120, 240, 1'000, 1'000'000
        };

        for (const auto fps : rates)
        {
            const auto expectedDuration = TimeUnitsPerSecond / fps;
            assert(expectedDuration != 0);

            // Deterministic generated inputs cover both wall-clock advances and
            // the monotonic clamp when a caller supplies a later prior sample end.
            std::uint64_t state = 0x9E3779B97F4A7C15ULL ^ fps;
            for (std::uint64_t i = 1; i <= 2'000; ++i)
            {
                state = state * 6364136223846793005ULL + 1442695040888963407ULL;
                const std::uint64_t elapsed = state % 50'000'000'000ULL;
                state = state * 6364136223846793005ULL + 1442695040888963407ULL;
                const std::uint64_t previousEnd = state % 50'000'000'000ULL;
                const std::uint64_t framesWritten = 1 + (state % 100'000ULL);

                VideoFrameTiming result{};
                assert(TryCalculateVideoFrameTiming(
                    7'000'000'000ULL + elapsed,
                    7'000'000'000ULL,
                    fps,
                    previousEnd,
                    framesWritten,
                    result));

                const std::uint64_t expectedTime = (std::max)(elapsed, previousEnd);
                const std::uint64_t wholeSeconds = expectedTime / TimeUnitsPerSecond;
                const std::uint64_t remainder = expectedTime % TimeUnitsPerSecond;
                const std::uint64_t expectedIntervals =
                    wholeSeconds * fps + (remainder * fps) / TimeUnitsPerSecond;
                const std::uint64_t expectedMissed = expectedIntervals > framesWritten
                    ? expectedIntervals - framesWritten : 0;

                assert(result.sampleTime100ns == expectedTime);
                assert(result.sampleDuration100ns == expectedDuration);
                assert(result.missedFrameIntervals == expectedMissed);
                assert(result.sampleTime100ns >= previousEnd);
            }
        }
    }

    void CheckFailureDoesNotMutateOutput()
    {
        VideoFrameTiming result{17, 19, 23};
        const auto unchanged = result;
        assert(!TryCalculateVideoFrameTiming(
            0, 0, (std::numeric_limits<std::uint32_t>::max)(),
            0, 1, result));
        assert(result.sampleTime100ns == unchanged.sampleTime100ns);
        assert(result.sampleDuration100ns == unchanged.sampleDuration100ns);
        assert(result.missedFrameIntervals == unchanged.missedFrameIntervals);

        // This input overflows elapsed-frame interval arithmetic and must fail
        // rather than publish partially calculated timing.
        assert(!TryCalculateVideoFrameTiming(
            (std::numeric_limits<std::uint64_t>::max)(),
            0,
            (std::numeric_limits<std::uint32_t>::max)(),
            0,
            1,
            result));
        assert(result.sampleTime100ns == unchanged.sampleTime100ns);
        assert(result.sampleDuration100ns == unchanged.sampleDuration100ns);
        assert(result.missedFrameIntervals == unchanged.missedFrameIntervals);
    }
}

int main()
{
    CheckTimingProperties();
    CheckFailureDoesNotMutateOutput();
    return 0;
}
