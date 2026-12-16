#pragma once

#include "GPlatform/Timeline/TimelineVisualEffectsEngine.hpp"

#include <cstdint>
#include <functional>
#include <vector>

namespace GPlatform::Timeline {

struct OfflineTimelineRenderConfig {
    Tick start = 0;
    Tick end = 0; // exclusive; zero selects the timeline duration.
    std::vector<TimelineVisualEffect> effects;
};

struct OfflineTimelineRenderStats {
    std::uint64_t framesRendered = 0;
    std::uint64_t framesFailed = 0;
    Tick lastPresentationTime = 0;
    bool completed = false;
};

// Deterministic offline frame renderer. The frame source owns decoding and the
// frame sink owns encoding/container output; both are injected so this renderer
// shares the exact same composition, transition, automation and effects path
// as interactive Preview without depending on a UI or D3D device.
class TimelineOfflineRenderer final {
public:
    using FrameProvider = TimelineVisualEffectsEngine::FrameProvider;
    using FrameSink = std::function<bool(std::uint64_t, Tick, const Media::DecodedSample&)>;
    using CancelCheck = std::function<bool()>;

    explicit TimelineOfflineRenderer(const TimelineVideoCompositionRuntime& composition) noexcept
        : m_evaluator(composition) {}

    [[nodiscard]] OfflineTimelineRenderStats Render(const TimelineEngine& timeline,
        const OfflineTimelineRenderConfig& config, const FrameProvider& frameProvider,
        const FrameSink& frameSink, const CancelCheck& cancel = {}) const noexcept;

private:
    TimelineVisualEffectsEngine m_evaluator;
};

}
