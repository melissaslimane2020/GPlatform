#pragma once

#include <cstdint>
#include <limits>

namespace GPlatform::Audio {

// All audio editing positions are non-negative integer frames. Time conversion
// uses integer rational arithmetic only: nearest ties upward, with explicit
// overflow failure. Segment and loop ranges are half-open [start, end).
enum class AudioFrameRounding : std::uint8_t { Floor, NearestTiesUp, Ceil };

[[nodiscard]] constexpr bool AudioTimeToFrame(std::uint64_t timeUnits,
    std::uint32_t unitsPerSecond, std::uint32_t sampleRate,
    std::uint64_t& frame, AudioFrameRounding rounding = AudioFrameRounding::NearestTiesUp) noexcept
{
    frame = 0;
    if (unitsPerSecond == 0 || sampleRate == 0) return false;
    const auto whole = timeUnits / unitsPerSecond;
    const auto remainder = timeUnits % unitsPerSecond;
    if (whole > (std::numeric_limits<std::uint64_t>::max)() / sampleRate) return false;
    const auto fractionalNumerator = remainder * static_cast<std::uint64_t>(sampleRate);
    auto fractional = fractionalNumerator / unitsPerSecond;
    const auto residue = fractionalNumerator % unitsPerSecond;
    if (rounding == AudioFrameRounding::Ceil && residue != 0) ++fractional;
    else if (rounding == AudioFrameRounding::NearestTiesUp &&
        residue >= (static_cast<std::uint64_t>(unitsPerSecond) + 1u) / 2u) ++fractional;
    const auto base = whole * sampleRate;
    if (base > (std::numeric_limits<std::uint64_t>::max)() - fractional) return false;
    frame = base + fractional;
    return true;
}

[[nodiscard]] constexpr bool AudioFrameToTime(std::uint64_t frame,
    std::uint32_t sampleRate, std::uint32_t unitsPerSecond,
    std::uint64_t& timeUnits, AudioFrameRounding rounding = AudioFrameRounding::NearestTiesUp) noexcept
{
    timeUnits = 0;
    if (sampleRate == 0 || unitsPerSecond == 0) return false;
    const auto whole = frame / sampleRate;
    const auto remainder = frame % sampleRate;
    if (whole > (std::numeric_limits<std::uint64_t>::max)() / unitsPerSecond) return false;
    const auto fractionalNumerator = remainder * static_cast<std::uint64_t>(unitsPerSecond);
    auto fractional = fractionalNumerator / sampleRate;
    const auto residue = fractionalNumerator % sampleRate;
    if (rounding == AudioFrameRounding::Ceil && residue != 0) ++fractional;
    else if (rounding == AudioFrameRounding::NearestTiesUp &&
        residue >= (static_cast<std::uint64_t>(sampleRate) + 1u) / 2u) ++fractional;
    const auto base = whole * unitsPerSecond;
    if (base > (std::numeric_limits<std::uint64_t>::max)() - fractional) return false;
    timeUnits = base + fractional;
    return true;
}

// Snap to a positive frame grid. Exact half-grid ties choose the later frame.
[[nodiscard]] constexpr bool SnapAudioFrame(std::uint64_t frame,
    std::uint64_t gridFrames, std::uint64_t& snapped) noexcept
{
    snapped = 0;
    if (gridFrames == 0) return false;
    auto quotient = frame / gridFrames;
    const auto remainder = frame % gridFrames;
    if (remainder >= (gridFrames / 2u) + (gridFrames % 2u)) {
        if (quotient == (std::numeric_limits<std::uint64_t>::max)()) return false;
        ++quotient;
    }
    if (quotient > (std::numeric_limits<std::uint64_t>::max)() / gridFrames) return false;
    snapped = quotient * gridFrames;
    return true;
}

[[nodiscard]] constexpr bool IsValidAudioFrameRange(std::uint64_t start,
    std::uint64_t end) noexcept
{
    return start < end; // end is exclusive; adjacent ranges may share a boundary.
}

} // namespace GPlatform::Audio
