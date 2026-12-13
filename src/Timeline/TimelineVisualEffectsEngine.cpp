#include "GPlatform/Timeline/TimelineVisualEffectsEngine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>

namespace GPlatform::Timeline {
namespace {
bool ValidFrame(const Media::DecodedSample& frame) noexcept {
    if (frame.kind != Media::DecoderStreamKind::Video || frame.width == 0 ||
        frame.height == 0 || frame.width > 16384 || frame.height > 16384 ||
        frame.strideBytes <= 0) return false;
    const auto row = static_cast<std::uint64_t>(frame.width) * 4U;
    return static_cast<std::uint64_t>(frame.strideBytes) >= row &&
        static_cast<std::uint64_t>(frame.strideBytes) * frame.height <= frame.data.size();
}
unsigned char* Pixel(Media::DecodedSample& frame, std::uint32_t x, std::uint32_t y) noexcept {
    return reinterpret_cast<unsigned char*>(frame.data.data() +
        static_cast<std::size_t>(y) * static_cast<std::size_t>(frame.strideBytes) +
        static_cast<std::size_t>(x) * 4U);
}
const unsigned char* Pixel(const Media::DecodedSample& frame, std::uint32_t x, std::uint32_t y) noexcept {
    return reinterpret_cast<const unsigned char*>(frame.data.data() +
        static_cast<std::size_t>(y) * static_cast<std::size_t>(frame.strideBytes) +
        static_cast<std::size_t>(x) * 4U);
}
unsigned char ClampByte(double value) noexcept {
    return static_cast<unsigned char>((std::clamp)(std::lround(value), 0L, 255L));
}
bool ValidEffect(const TimelineVisualEffect& effect) noexcept {
    if (!std::isfinite(effect.intensity) || !std::isfinite(effect.secondary) ||
        static_cast<unsigned>(effect.type) > static_cast<unsigned>(TimelineVisualEffectType::ColorCorrection))
        return false;
    switch (effect.type) {
    case TimelineVisualEffectType::Exposure: return effect.intensity >= -16.0 && effect.intensity <= 16.0;
    case TimelineVisualEffectType::BrightnessContrast:
        return effect.intensity >= -1.0 && effect.intensity <= 1.0 &&
            effect.secondary >= 0.0 && effect.secondary <= 4.0;
    case TimelineVisualEffectType::Saturation: return effect.intensity >= 0.0 && effect.intensity <= 2.0;
    case TimelineVisualEffectType::Gamma: return effect.intensity >= 0.1 && effect.intensity <= 4.0;
    case TimelineVisualEffectType::GaussianBlur: return effect.intensity >= 0.0 && effect.intensity <= 8.0;
    case TimelineVisualEffectType::Vignette: return effect.intensity >= 0.0 && effect.intensity <= 1.0;
    case TimelineVisualEffectType::Sharpen: return effect.intensity >= 0.0 && effect.intensity <= 2.0;
    case TimelineVisualEffectType::ColorCorrection: return ColorScience::Valid(effect.colorCorrection);
    }
    return false;
}
void BlurPass(const Media::DecodedSample& source, Media::DecodedSample& destination,
    int radius, bool horizontal) {
    destination = source;
    if (radius <= 0) return;
    for (std::uint32_t y = 0; y < source.height; ++y) {
        for (std::uint32_t x = 0; x < source.width; ++x) {
            auto* dst = Pixel(destination, x, y);
            for (int channel = 0; channel < 3; ++channel) {
                unsigned int sum = 0, count = 0;
                for (int offset = -radius; offset <= radius; ++offset) {
                    const int sx = horizontal ? (std::clamp)(static_cast<int>(x) + offset, 0, static_cast<int>(source.width) - 1) : static_cast<int>(x);
                    const int sy = horizontal ? static_cast<int>(y) : (std::clamp)(static_cast<int>(y) + offset, 0, static_cast<int>(source.height) - 1);
                    sum += Pixel(source, static_cast<std::uint32_t>(sx), static_cast<std::uint32_t>(sy))[channel];
                    ++count;
                }
                dst[channel] = static_cast<unsigned char>(sum / count);
            }
            dst[3] = Pixel(source, x, y)[3];
        }
    }
}
void MakeBlur(const Media::DecodedSample& source, int radius, Media::DecodedSample& result) {
    if (radius <= 0) { result = source; return; }
    Media::DecodedSample horizontal;
    BlurPass(source, horizontal, radius, true);
    BlurPass(horizontal, result, radius, false);
}
}

bool ApplyColorCorrection(const Media::DecodedSample& input,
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
                std::array<double, 3> rgb{
                    ColorScience::SrgbToLinear(src[2] / 255.0),
                    ColorScience::SrgbToLinear(src[1] / 255.0),
                    ColorScience::SrgbToLinear(src[0] / 255.0)
                };
                for (std::size_t channel = 0; channel < 3; ++channel) {
                    double value = rgb[channel] * exposure * whiteBalance[channel];
                    value = (value - p.pivot) * p.contrast + p.pivot;
                    value = (value + p.lift[channel]) * p.gain[channel];
                    rgb[channel] = std::pow((std::max)(0.0, value), 1.0 / p.gamma[channel]);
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
    } catch (...) { output = {}; return false; }
}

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

bool TimelineVisualEffectsEngine::ApplyEffects(const Media::DecodedSample& input,
    const std::vector<TimelineVisualEffect>& effects, Media::DecodedSample& output) const noexcept {
    output = {};
    if (!ValidFrame(input)) return false;
    try {
        Media::DecodedSample current = input;
        for (const auto& effect : effects) {
            if (!ValidEffect(effect)) return false;
            if (!effect.enabled) continue;
            const bool neutral = [&]() {
                switch (effect.type) {
                case TimelineVisualEffectType::Exposure: return effect.intensity == 0.0;
                case TimelineVisualEffectType::BrightnessContrast: return effect.intensity == 0.0 && effect.secondary == 1.0;
                case TimelineVisualEffectType::Saturation: return effect.intensity == 1.0;
                case TimelineVisualEffectType::Gamma: return effect.intensity == 1.0;
                case TimelineVisualEffectType::GaussianBlur: return effect.intensity == 0.0;
                case TimelineVisualEffectType::Vignette: return effect.intensity == 0.0;
                case TimelineVisualEffectType::Sharpen: return effect.intensity == 0.0;
                case TimelineVisualEffectType::ColorCorrection: return false;
                }
                return true;
            }();
            if (neutral) continue;
            if (effect.type == TimelineVisualEffectType::ColorCorrection) {
                Media::DecodedSample corrected;
                if (!ApplyColorCorrection(current, effect.colorCorrection, corrected)) return false;
                current = std::move(corrected);
                continue;
            }
            Media::DecodedSample blurred;
            const int radius = static_cast<int>(std::ceil(effect.intensity));
            if (effect.type == TimelineVisualEffectType::GaussianBlur)
                MakeBlur(current, radius, blurred);
            else if (effect.type == TimelineVisualEffectType::Sharpen && radius > 0)
                MakeBlur(current, radius, blurred);

            const double centerX = (static_cast<double>(current.width) - 1.0) * 0.5;
            const double centerY = (static_cast<double>(current.height) - 1.0) * 0.5;
            const double maxDistance = std::max(1.0, std::sqrt(centerX * centerX + centerY * centerY));
            const double exposure = std::exp2(effect.intensity);
            for (std::uint32_t y = 0; y < current.height; ++y) {
                for (std::uint32_t x = 0; x < current.width; ++x) {
                    const auto* original = Pixel(current, x, y);
                    auto* destination = Pixel(current, x, y);
                    const auto* blurPixel = (effect.type == TimelineVisualEffectType::GaussianBlur ||
                        effect.type == TimelineVisualEffectType::Sharpen) && radius > 0
                        ? Pixel(blurred, x, y) : original;
                    const double distance = std::sqrt(std::pow((static_cast<double>(x) - centerX) / maxDistance, 2.0) +
                        std::pow((static_cast<double>(y) - centerY) / maxDistance, 2.0));
                    const double vignette = effect.type == TimelineVisualEffectType::Vignette
                        ? (std::clamp)(1.0 - effect.intensity * distance * distance * 1.7, 0.0, 1.0) : 1.0;
                    const double b = original[0], g = original[1], r = original[2];
                    const double luma = 0.114 * b + 0.587 * g + 0.299 * r;
                    for (int channel = 0; channel < 3; ++channel) {
                        const double value = original[channel];
                        double transformed = value;
                        switch (effect.type) {
                        case TimelineVisualEffectType::Exposure: transformed = value * exposure; break;
                        case TimelineVisualEffectType::BrightnessContrast:
                            transformed = ((value / 255.0 - 0.5) * effect.secondary + 0.5 + effect.intensity) * 255.0;
                            break;
                        case TimelineVisualEffectType::Saturation:
                            transformed = luma + (value - luma) * effect.intensity;
                            break;
                        case TimelineVisualEffectType::Gamma:
                            transformed = std::pow((std::clamp)(value / 255.0, 0.0, 1.0), 1.0 / effect.intensity) * 255.0;
                            break;
                        case TimelineVisualEffectType::GaussianBlur: transformed = blurPixel[channel]; break;
                        case TimelineVisualEffectType::Vignette: transformed = value * vignette; break;
                        case TimelineVisualEffectType::Sharpen:
                            transformed = value + (value - blurPixel[channel]) * effect.intensity;
                            break;
                        }
                        destination[channel] = ClampByte(transformed);
                    }
                    destination[3] = original[3];
                }
            }
        }
        output = std::move(current);
        return true;
    } catch (...) {
        output = {};
        return false;
    }
}

bool TimelineVisualEffectsEngine::EvaluateTimelineFrame(const TimelineEngine& timeline,
    Tick timelinePts, const FrameProvider& frameProvider,
    const std::vector<TimelineVisualEffect>& effects, Media::DecodedSample& output) const noexcept {
    output = {};
    if (!frameProvider || timelinePts < 0) return false;
    try {
        const auto active = timeline.Evaluate(timelinePts);
        if (active.empty()) return false;
        const auto transitions = timeline.EvaluateTransitions(timelinePts);
        const ActiveTransition* selected = transitions.empty() ? nullptr : &transitions.front();
        Media::DecodedSample composed;
        std::vector<TimelineVideoCompositionLayer> layers;
        std::vector<Media::DecodedSample> decoded;
        decoded.reserve(active.size());
        layers.reserve(active.size() + (selected ? 1U : 0U));
        if (selected) {
            Media::DecodedSample outgoing, incoming;
            if (!frameProvider(selected->outgoing, outgoing) ||
                !frameProvider(selected->incoming, incoming)) return false;
            if (!ColorGradingDetail::IsNeutral(selected->outgoing.clip.colorGrading)) {
                Media::DecodedSample graded;
                if (!ApplyColorGrading(outgoing, selected->outgoing.clip.colorGrading, graded)) return false;
                outgoing = std::move(graded);
            }
            if (!ColorGradingDetail::IsNeutral(selected->incoming.clip.colorGrading)) {
                Media::DecodedSample graded;
                if (!ApplyColorGrading(incoming, selected->incoming.clip.colorGrading, graded)) return false;
                incoming = std::move(graded);
            }
            if (!m_composition.ComposeTransition(timelinePts, outgoing, incoming,
                static_cast<TimelineTransitionType>(selected->transition.type),
                selected->progress, composed)) return false;
            const auto order = (std::max)(selected->outgoing.track.order, selected->incoming.track.order);
            layers.push_back({&composed, order, 1.0f});
        }
        for (const auto& clip : active) {
            if (clip.track.type != TrackType::Video || !clip.track.visible ||
                !clip.track.enabled) continue;
            if (selected && (clip.clip.id == selected->outgoing.clip.id ||
                clip.clip.id == selected->incoming.clip.id)) continue;
            Media::DecodedSample frame;
            if (!frameProvider(clip, frame)) continue;
            if (!ColorGradingDetail::IsNeutral(clip.clip.colorGrading)) {
                Media::DecodedSample graded;
                if (!ApplyColorGrading(frame, clip.clip.colorGrading, graded)) return false;
                frame = std::move(graded);
            }
            float opacity = 1.0f;
            for (const auto& lane : clip.clip.automation) {
                if (lane.property != ClipProperty::Opacity) continue;
                const auto value = lane.Evaluate(clip.clipLocalPosition);
                if (value && std::isfinite(*value))
                    opacity = static_cast<float>((std::clamp)(*value, 0.0, 1.0));
                break;
            }
            decoded.push_back(std::move(frame));
            layers.push_back({&decoded.back(), clip.track.order, opacity});
        }
        if (!selected && layers.empty()) return false;
        if (!selected) {
            if (!m_composition.Compose(timelinePts, layers, composed)) return false;
        } else if (layers.size() > 1) {
            Media::DecodedSample overlayComposite;
            if (!m_composition.Compose(timelinePts, layers, overlayComposite)) return false;
            composed = std::move(overlayComposite);
        }
        return ApplyEffects(composed, effects, output);
    } catch (...) {
        output = {};
        return false;
    }
}

bool TimelineVisualEffectsEngine::EvaluateLayers(Tick timelinePts,
    const std::vector<TimelineVideoCompositionLayer>& layers,
    const std::vector<TimelineVisualEffect>& effects,
    Media::DecodedSample& output) const noexcept {
    output = {};
    Media::DecodedSample composed;
    if (!m_composition.Compose(timelinePts, layers, composed)) return false;
    return ApplyEffects(composed, effects, output);
}

bool TimelineVisualEffectsEngine::EvaluateTransition(Tick timelinePts,
    const Media::DecodedSample& outgoing, const Media::DecodedSample& incoming,
    TimelineTransitionType transition, double progress,
    const std::vector<TimelineVisualEffect>& effects,
    Media::DecodedSample& output) const noexcept {
    output = {};
    Media::DecodedSample transitioned;
    if (!m_composition.ComposeTransition(timelinePts, outgoing, incoming,
        transition, progress, transitioned)) return false;
    return ApplyEffects(transitioned, effects, output);
}
}
