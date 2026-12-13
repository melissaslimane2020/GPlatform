#pragma once

#include "GPlatform/Media/MediaFoundationDecoder.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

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

// Reference CPU path for the current RGB32/BGRA8 decoder contract. Input and
// output are sRGB encoded; all primary operations are evaluated in linear light.
// This SDR path intentionally does not claim to preserve HDR values: BGRA8 input
// has already quantized/clamped them before this function receives the frame.
inline bool ApplyColorCorrection(const Media::DecodedSample& input,
    const ColorCorrectionParameters& p, Media::DecodedSample& output) noexcept {
    output = {};
    if (!ColorScience::Valid(p) || input.kind != Media::DecoderStreamKind::Video ||
        input.width == 0 || input.height == 0 || input.width > 16384 || input.height > 16384 ||
        input.strideBytes <= 0 ||
        static_cast<std::uint64_t>(input.strideBytes) < static_cast<std::uint64_t>(input.width) * 4U ||
        static_cast<std::uint64_t>(input.strideBytes) * input.height > input.data.size()) return false;
    try {
        output = input;
        const double exposure = std::exp2(p.exposureStops);
        const std::array<double, 3> whiteBalance{
            1.0 + 0.18 * p.temperature - 0.08 * p.tint,
            1.0 + 0.04 * p.tint,
            1.0 - 0.18 * p.temperature - 0.08 * p.tint
        };
        for (std::uint32_t y = 0; y < input.height; ++y) {
            const auto row = static_cast<std::size_t>(y) * static_cast<std::size_t>(input.strideBytes);
            for (std::uint32_t x = 0; x < input.width; ++x) {
                const auto offset = row + static_cast<std::size_t>(x) * 4U;
                const auto* src = reinterpret_cast<const std::uint8_t*>(input.data.data() + offset);
                auto* dst = reinterpret_cast<std::uint8_t*>(output.data.data() + offset);
                // RGB channel order in processing arrays; storage is BGRA.
                std::array<double, 3> rgb{
                    ColorScience::SrgbToLinear(src[2] / 255.0),
                    ColorScience::SrgbToLinear(src[1] / 255.0),
                    ColorScience::SrgbToLinear(src[0] / 255.0)
                };
                for (std::size_t c = 0; c < 3; ++c) {
                    double v = rgb[c] * exposure * whiteBalance[c];
                    v = (v - p.pivot) * p.contrast + p.pivot;
                    v = (v + p.lift[c]) * p.gain[c];
                    v = std::pow((std::max)(0.0, v), 1.0 / p.gamma[c]);
                    rgb[c] = v;
                }
                const double luma = 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2];
                for (double& channel : rgb) {
                    channel = luma + (channel - luma) * p.saturation;
                    channel = ColorScience::ToneMap(channel, p.toneMap);
                    channel = (std::clamp)(ColorScience::LinearToSrgb(channel), 0.0, 1.0);
                }
                dst[2] = static_cast<std::uint8_t>(std::lround(rgb[0] * 255.0));
                dst[1] = static_cast<std::uint8_t>(std::lround(rgb[1] * 255.0));
                dst[0] = static_cast<std::uint8_t>(std::lround(rgb[2] * 255.0));
                dst[3] = src[3];
            }
        }
        return true;
    } catch (...) {
        output = {};
        return false;
    }
}

} // namespace GPlatform::Timeline
