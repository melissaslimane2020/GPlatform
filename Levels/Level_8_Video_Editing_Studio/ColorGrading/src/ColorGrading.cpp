#include "GPlatform/Timeline/ColorGrading.hpp"
#include "GPlatform/Media/MediaFoundationDecoder.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>

namespace GPlatform::Timeline {

bool ApplyColorGrading(const Media::DecodedSample& input,
    const ColorGradingParameters& p, Media::DecodedSample& output,
    const CubeLut* suppliedLut) noexcept {
    output = {};
    if (!ColorGradingDetail::Valid(p) ||
        input.kind != Media::DecoderStreamKind::Video || input.width == 0 || input.height == 0 ||
        input.strideBytes <= 0 || static_cast<std::uint64_t>(input.strideBytes) <
            static_cast<std::uint64_t>(input.width) * 4U ||
        static_cast<std::uint64_t>(input.strideBytes) * input.height > input.data.size()) return false;
    try {
        std::shared_ptr<const CubeLut> resolved;
        const CubeLut* lut = suppliedLut;
        if (!p.lutReference.empty() && !lut) {
            resolved = ResolveCubeLut(p.lutReference);
            lut = resolved.get();
        }
        if (!p.lutReference.empty() && (!lut || !lut->IsValid())) return false;
        if (p.lutReference.empty()) lut = nullptr;
        output = input;
        for (std::uint32_t y = 0; y < input.height; ++y) {
            for (std::uint32_t x = 0; x < input.width; ++x) {
                const auto offset = static_cast<std::size_t>(y) * static_cast<std::size_t>(input.strideBytes) +
                    static_cast<std::size_t>(x) * 4U;
                const auto* src = reinterpret_cast<const std::uint8_t*>(input.data.data() + offset);
                auto* dst = reinterpret_cast<std::uint8_t*>(output.data.data() + offset);
                std::array<double, 3> rgb{
                    ColorScience::SrgbToLinear(src[2] / 255.0),
                    ColorScience::SrgbToLinear(src[1] / 255.0),
                    ColorScience::SrgbToLinear(src[0] / 255.0)
                };
                for (double& channel : rgb) channel = ColorGradingDetail::EvaluateCurve(p.master, channel);
                rgb[0] = ColorGradingDetail::EvaluateCurve(p.red, rgb[0]);
                rgb[1] = ColorGradingDetail::EvaluateCurve(p.green, rgb[1]);
                rgb[2] = ColorGradingDetail::EvaluateCurve(p.blue, rgb[2]);
                const double luma = 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2];
                const double shadow = std::pow((std::clamp)(1.0 - luma, 0.0, 1.0), 2.0);
                const double highlight = std::pow((std::clamp)(luma, 0.0, 1.0), 2.0);
                const double mid = (std::max)(0.0, 1.0 - shadow - highlight);
                const std::array<double, 3> weights{shadow, mid, highlight};
                const std::array<const ColorWheel*, 3> wheels{&p.shadows, &p.midtones, &p.highlights};
                for (std::size_t wheel = 0; wheel < 3; ++wheel)
                    for (std::size_t channel = 0; channel < 3; ++channel)
                        rgb[channel] += wheels[wheel]->offset[channel] * weights[wheel] * wheels[wheel]->strength;
                const double currentLuma = 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2];
                const double curvedLuma = ColorGradingDetail::EvaluateCurve(p.luma,
                    (std::clamp)(currentLuma, 0.0, 1.0));
                if (currentLuma > 1e-9) for (double& channel : rgb) channel *= curvedLuma / currentLuma;
                const double hue = ColorGradingDetail::HueDegrees(rgb[0], rgb[1], rgb[2]);
                double total = 0.0, hueShift = 0.0, saturation = 1.0, lumaScale = 1.0;
                for (const auto& band : p.hueBands) {
                    double delta = std::abs(hue - band.centerDegrees);
                    delta = (std::min)(delta, 360.0 - delta);
                    const double q = (std::max)(0.0, 1.0 - delta / band.widthDegrees);
                    const double weight = q * q * (3.0 - 2.0 * q);
                    total += weight;
                    hueShift += band.hueShiftDegrees * weight;
                    saturation += (band.saturation - 1.0) * weight;
                    lumaScale += (band.luma - 1.0) * weight;
                }
                if (total > 1e-9) {
                    hueShift /= total;
                    saturation = 1.0 + (saturation - 1.0) / total;
                    lumaScale = 1.0 + (lumaScale - 1.0) / total;
                }
                rgb = ColorGradingDetail::RotateHue(rgb[0], rgb[1], rgb[2], hueShift);
                const double gradedLuma = 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2];
                for (double& channel : rgb)
                    channel = (gradedLuma + (channel - gradedLuma) * saturation) * lumaScale;
                if (lut && p.lutIntensity > 0.0) {
                    const auto mapped = lut->Apply(rgb, p.lutInterpolation);
                    for (std::size_t channel = 0; channel < 3; ++channel)
                        rgb[channel] = rgb[channel] * (1.0 - p.lutIntensity) + mapped[channel] * p.lutIntensity;
                }
                dst[2] = static_cast<std::uint8_t>(std::lround((std::clamp)(ColorScience::LinearToSrgb(rgb[0]), 0.0, 1.0) * 255.0));
                dst[1] = static_cast<std::uint8_t>(std::lround((std::clamp)(ColorScience::LinearToSrgb(rgb[1]), 0.0, 1.0) * 255.0));
                dst[0] = static_cast<std::uint8_t>(std::lround((std::clamp)(ColorScience::LinearToSrgb(rgb[2]), 0.0, 1.0) * 255.0));
                dst[3] = src[3];
            }
        }
        return true;
    } catch (...) { output = {}; return false; }
}

} // namespace GPlatform::Timeline
