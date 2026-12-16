#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace GPlatform::Media { struct DecodedSample; enum class DecoderStreamKind : std::uint8_t; }

namespace GPlatform::Timeline {

enum class ColorToneMap : std::uint8_t { None, Reinhard, Aces, Neutral };

struct ColorCorrectionParameters {
    double exposureStops = 0.0;
    double contrast = 1.0;
    double pivot = 0.18;
    double saturation = 1.0;
    double temperature = 0.0; // normalized [-1,1], warm positive
    double tint = 0.0;       // normalized [-1,1], magenta positive
    std::array<double, 3> lift{0.0, 0.0, 0.0};
    std::array<double, 3> gamma{1.0, 1.0, 1.0};
    std::array<double, 3> gain{1.0, 1.0, 1.0};
    ColorToneMap toneMap = ColorToneMap::None;
};

namespace ColorScience {
inline double SrgbToLinear(double v) noexcept {
    return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
}
inline double LinearToSrgb(double v) noexcept {
    return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055;
}
inline bool Valid(const ColorCorrectionParameters& p) noexcept {
    if (!std::isfinite(p.exposureStops) || p.exposureStops < -16.0 || p.exposureStops > 16.0 ||
        !std::isfinite(p.contrast) || p.contrast < 0.0 || p.contrast > 4.0 ||
        !std::isfinite(p.pivot) || p.pivot <= 0.0 || p.pivot > 1.0 ||
        !std::isfinite(p.saturation) || p.saturation < 0.0 || p.saturation > 3.0 ||
        !std::isfinite(p.temperature) || p.temperature < -1.0 || p.temperature > 1.0 ||
        !std::isfinite(p.tint) || p.tint < -1.0 || p.tint > 1.0 ||
        static_cast<unsigned>(p.toneMap) > static_cast<unsigned>(ColorToneMap::Neutral)) return false;
    for (std::size_t i = 0; i < 3; ++i)
        if (!std::isfinite(p.lift[i]) || p.lift[i] < -1.0 || p.lift[i] > 1.0 ||
            !std::isfinite(p.gamma[i]) || p.gamma[i] < 0.1 || p.gamma[i] > 4.0 ||
            !std::isfinite(p.gain[i]) || p.gain[i] < 0.0 || p.gain[i] > 4.0) return false;
    return true;
}
inline bool IsNeutral(const ColorCorrectionParameters& p) noexcept {
    if (p.exposureStops != 0.0 || p.contrast != 1.0 || p.pivot != 0.18 ||
        p.saturation != 1.0 || p.temperature != 0.0 || p.tint != 0.0 ||
        p.toneMap != ColorToneMap::None) return false;
    for (std::size_t i = 0; i < 3; ++i)
        if (p.lift[i] != 0.0 || p.gamma[i] != 1.0 || p.gain[i] != 1.0) return false;
    return true;
}
inline double ToneMap(double x, ColorToneMap mode) noexcept {
    x = (std::max)(0.0, x);
    switch (mode) {
    case ColorToneMap::None: return x;
    case ColorToneMap::Reinhard: return x / (1.0 + x);
    case ColorToneMap::Aces:
        return (std::clamp)((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
    case ColorToneMap::Neutral: {
        constexpr double start = 0.8, length = 0.2, compression = 0.3;
        if (x < start) return x;
        const double t = (x - start) / length;
        return start + length * (t / (1.0 + compression * t));
    }
    }
    return x;
}
} // namespace ColorScience

[[nodiscard]] bool ApplyColorCorrection(const Media::DecodedSample& input,
    const ColorCorrectionParameters& parameters, Media::DecodedSample& output) noexcept;

} // namespace GPlatform::Timeline
