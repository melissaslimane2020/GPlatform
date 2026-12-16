#include "GPlatform/Creator/ScreenRecorder.hpp"
#include <cassert>

int main()
{
    using GPlatform::Creator::IsCaptureRegionWithinDisplay;

    assert(IsCaptureRegionWithinDisplay(1920, 1080, 0, 0, 1920, 1080));
    assert(IsCaptureRegionWithinDisplay(1920, 1080, 100, 50, 640, 480));
    assert(IsCaptureRegionWithinDisplay(1920, 1080, 1880, 1040, 40, 40));

    assert(!IsCaptureRegionWithinDisplay(1920, 1080, -1, 0, 10, 10));
    assert(!IsCaptureRegionWithinDisplay(1920, 1080, 0, -1, 10, 10));
    assert(!IsCaptureRegionWithinDisplay(1920, 1080, 0, 0, 0, 10));
    assert(!IsCaptureRegionWithinDisplay(1920, 1080, 0, 0, 10, 1));
    assert(!IsCaptureRegionWithinDisplay(1920, 1080, 1919, 0, 2, 10));
    assert(!IsCaptureRegionWithinDisplay(1920, 1080, 0, 1079, 10, 2));
    assert(!IsCaptureRegionWithinDisplay(1920, 1080, 1920, 0, 2, 2));
    assert(!IsCaptureRegionWithinDisplay(0, 1080, 0, 0, 2, 2));
    assert(!IsCaptureRegionWithinDisplay(1920, 0, 0, 0, 2, 2));
    using GPlatform::Creator::TryCalculateVideoFrameTiming;
    using GPlatform::Creator::VideoFrameTiming;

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
