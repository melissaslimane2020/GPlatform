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
