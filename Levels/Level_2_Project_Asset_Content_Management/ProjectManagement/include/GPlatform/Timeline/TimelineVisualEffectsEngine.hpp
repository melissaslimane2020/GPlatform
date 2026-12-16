#pragma once

#include "GPlatform/Timeline/TimelineVideoCompositionRuntime.hpp"
#include "GPlatform/Timeline/ColorCorrection.hpp"
#include <cstdint>
#include <functional>
#include <vector>

namespace GPlatform::Timeline {
enum class TimelineVisualEffectType : std::uint8_t {
    Exposure, BrightnessContrast, Saturation, Gamma, GaussianBlur, Vignette, Sharpen, ColorCorrection
};

struct TimelineVisualEffect {
    TimelineVisualEffectType type = TimelineVisualEffectType::Exposure;
    // Exposure: stops; BrightnessContrast: intensity [-1,1], secondary [0,4];
    // Saturation: [0,2]; Gamma: [0.1,4]; Blur: radius [0,8] pixels;
    // Vignette: [0,1]; Sharpen: [0,2].
    double intensity = 0.0;
    double secondary = 1.0;
    bool enabled = true;
    ColorCorrectionParameters colorCorrection{};
};

// Deterministic CPU evaluation shared by Preview and offline rendering.
// It owns no viewport/decoder/export device: both consumers submit the same
// ordered stack and use the same composed BGRA frame and timeline PTS.
class TimelineVisualEffectsEngine final {
public:
    explicit TimelineVisualEffectsEngine(const TimelineVideoCompositionRuntime& composition) noexcept
        : m_composition(composition) {}

    [[nodiscard]] bool ApplyEffects(const Media::DecodedSample& input,
        const std::vector<TimelineVisualEffect>& effects,
        Media::DecodedSample& output) const noexcept;

    using FrameProvider = std::function<bool(const ActiveClip&, Media::DecodedSample&)>;

    [[nodiscard]] bool EvaluateTimelineFrame(const TimelineEngine& timeline, Tick timelinePts,
        const FrameProvider& frameProvider, const std::vector<TimelineVisualEffect>& effects,
        Media::DecodedSample& output) const noexcept;

    [[nodiscard]] bool EvaluateLayers(Tick timelinePts,
        const std::vector<TimelineVideoCompositionLayer>& layers,
        const std::vector<TimelineVisualEffect>& effects,
        Media::DecodedSample& output) const noexcept;

    [[nodiscard]] bool EvaluateTransition(Tick timelinePts,
        const Media::DecodedSample& outgoing, const Media::DecodedSample& incoming,
        TimelineTransitionType transition, double progress,
        const std::vector<TimelineVisualEffect>& effects,
        Media::DecodedSample& output) const noexcept;

private:
    const TimelineVideoCompositionRuntime& m_composition;
};
}
