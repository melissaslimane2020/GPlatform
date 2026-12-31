#include "GPlatform/Timing/FrameTiming.hpp"
#include <cassert>
#include <cstdint>
#include <limits>

int main()
{
    using GPlatform::Timing::MonotonicFrameClock;
    using GPlatform::Timing::TryCalculateVideoFrameTiming;
    using GPlatform::Timing::VideoFrameTiming;

    std::uint64_t converted = 0;
    assert(MonotonicFrameClock::TryConvertCounterTo100ns(10'000'000, 10'000'000, converted));
    assert(converted == 10'000'000);
    assert(MonotonicFrameClock::TryConvertCounterTo100ns(5'000'000, 10'000'000, converted));
    assert(converted == 5'000'000);
    assert(MonotonicFrameClock::TryConvertCounterTo100ns(12'345'678, 10'000'000, converted));
    assert(converted == 12'345'678);

    // Integer conversion truncates fractional 100-nanosecond ticks.
    assert(MonotonicFrameClock::TryConvertCounterTo100ns(1, 3, converted));
    assert(converted == 3'333'333);
    assert(MonotonicFrameClock::TryConvertCounterTo100ns(2, 3, converted));
    assert(converted == 6'666'666);

    // Exercise the overflow-avoiding fractional path (remainder * scale
    // cannot be represented in uint64_t, but the final result is small).
    constexpr std::uint64_t largeFrequency = std::uint64_t{1} << 63;
    assert(MonotonicFrameClock::TryConvertCounterTo100ns(
        largeFrequency / 2, largeFrequency, converted));
    assert(converted == 5'000'000);

    assert(!MonotonicFrameClock::TryConvertCounterTo100ns(1, 0, converted));
    converted = 41;
    assert(!MonotonicFrameClock::TryConvertCounterTo100ns(
        (std::numeric_limits<std::uint64_t>::max)(), 1, converted));
    assert(converted == 41);

    VideoFrameTiming timing{};
    assert(TryCalculateVideoFrameTiming(10'100'000, 10'000'000, 30, 0, 1, timing));
    assert(timing.sampleTime100ns == 100'000);
    assert(timing.sampleDuration100ns == 333'333);
    assert(timing.missedFrameIntervals == 0);

    // A delayed capture retains wall-clock alignment and exposes missed intervals.
    assert(TryCalculateVideoFrameTiming(21'000'000, 10'000'000, 30, 0, 2, timing));
    assert(timing.sampleTime100ns == 11'000'000);
    assert(timing.missedFrameIntervals == 31);

    // A timestamp may never move behind the previous sample's end.
    assert(TryCalculateVideoFrameTiming(10'050'000, 10'000'000, 30, 500'000, 2, timing));
    assert(timing.sampleTime100ns == 500'000);

    assert(!TryCalculateVideoFrameTiming(9'999'999, 10'000'000, 30, 0, 1, timing));
    assert(!TryCalculateVideoFrameTiming(10'100'000, 10'000'000, 0, 0, 1, timing));
    assert(!TryCalculateVideoFrameTiming(10'100'000, 10'000'000, 30, 0, 0, timing));
    return 0;
}
