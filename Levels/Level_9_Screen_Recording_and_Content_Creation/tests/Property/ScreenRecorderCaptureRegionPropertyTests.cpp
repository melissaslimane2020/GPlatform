#include "GPlatform/Creator/ScreenRecorder.hpp"

#include <cassert>
#include <cstdint>
#include <limits>

namespace
{
    // Independent, widened-arithmetic oracle for the public crop predicate.
    bool ReferenceAccepts(std::uint32_t displayWidth, std::uint32_t displayHeight,
        std::int32_t x, std::int32_t y, std::uint32_t width, std::uint32_t height) noexcept
    {
        if (displayWidth == 0 || displayHeight == 0 || x < 0 || y < 0 ||
            width < 2 || height < 2)
            return false;

        const auto right = static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) + width;
        const auto bottom = static_cast<std::uint64_t>(static_cast<std::uint32_t>(y)) + height;
        return right <= displayWidth && bottom <= displayHeight;
    }

    std::uint32_t Next(std::uint32_t& state) noexcept
    {
        // Fixed-seed LCG: deterministic across platforms and test runs.
        state = state * 1664525u + 1013904223u;
        return state;
    }
}

int main()
{
    using GPlatform::Creator::IsCaptureRegionWithinDisplay;

    // Exact-fit, one-pixel overflow, and signed-coordinate extremes.
    assert(IsCaptureRegionWithinDisplay(2, 2, 0, 0, 2, 2));
    assert(!IsCaptureRegionWithinDisplay(2, 2, 1, 0, 2, 2));
    assert(!IsCaptureRegionWithinDisplay(2, 2, 0, 1, 2, 2));
    assert(!IsCaptureRegionWithinDisplay(1920, 1080,
        (std::numeric_limits<std::int32_t>::min)(), 0, 2, 2));
    assert(!IsCaptureRegionWithinDisplay(1920, 1080, 0,
        (std::numeric_limits<std::int32_t>::min)(), 2, 2));

    // Compare the production predicate against the oracle over a broad,
    // reproducible set including zeroes, negative coordinates and UINT32_MAX.
    std::uint32_t random = 0x6D2B79F5u;
    for (std::uint32_t i = 0; i < 200000; ++i)
    {
        const auto displayWidth = Next(random);
        const auto displayHeight = Next(random);
        const auto rawX = Next(random);
        const auto rawY = Next(random);
        const auto x = static_cast<std::int32_t>(rawX);
        const auto y = static_cast<std::int32_t>(rawY);
        const auto width = Next(random);
        const auto height = Next(random);

        const bool expected = ReferenceAccepts(displayWidth, displayHeight,
            x, y, width, height);
        const bool actual = IsCaptureRegionWithinDisplay(displayWidth, displayHeight,
            x, y, width, height);
        assert(actual == expected);
    }

    // Explicit maximum-extent checks guard against accidental 32-bit addition.
    const auto maximum = (std::numeric_limits<std::uint32_t>::max)();
    assert(!IsCaptureRegionWithinDisplay(maximum, maximum, 1, 1, maximum, maximum));
    assert(IsCaptureRegionWithinDisplay(maximum, maximum, 0, 0, maximum, maximum));
    return 0;
}
