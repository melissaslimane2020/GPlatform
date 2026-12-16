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
    return 0;
}
