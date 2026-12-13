#include "GPlatform/Timeline/TimelineOfflineRenderer.hpp"

#include <algorithm>
#include <limits>

namespace GPlatform::Timeline {

OfflineTimelineRenderStats TimelineOfflineRenderer::Render(const TimelineEngine& timeline,
    const OfflineTimelineRenderConfig& config, const FrameProvider& frameProvider,
    const FrameSink& frameSink, const CancelCheck& cancel) const noexcept {
    OfflineTimelineRenderStats stats;
    if (!frameProvider || !frameSink || config.start < 0) {
        stats.framesFailed = 1;
        return stats;
    }
    try {
        const auto state = timeline.Snapshot();
        const Tick end = config.end == 0 ? state.duration : config.end;
        if (!state.frameRate.IsValid() || end <= config.start ||
            (state.duration > 0 && end > state.duration)) {
            stats.framesFailed = 1;
            return stats;
        }
        const auto firstFrame = state.frameRate.TicksToFrame(config.start);
        const auto endFrame = state.frameRate.TicksToFrame(end);
        if (!firstFrame || !endFrame || *endFrame <= *firstFrame ||
            *endFrame - *firstFrame > 100000000ULL) {
            stats.framesFailed = 1;
            return stats;
        }
        for (std::uint64_t frameIndex = *firstFrame; frameIndex < *endFrame; ++frameIndex) {
            if (cancel && cancel()) return stats;
            const auto pts = state.frameRate.FrameToTicks(frameIndex);
            if (!pts || *pts < config.start || *pts >= end) continue;
            Media::DecodedSample frame;
            if (!m_evaluator.EvaluateTimelineFrame(timeline, *pts, frameProvider,
                config.effects, frame)) {
                ++stats.framesFailed;
                return stats;
            }
            if (!frameSink(frameIndex, *pts, frame)) {
                ++stats.framesFailed;
                return stats;
            }
            ++stats.framesRendered;
            stats.lastPresentationTime = *pts;
        }
        stats.completed = stats.framesRendered > 0 && stats.framesFailed == 0;
        return stats;
    } catch (...) {
        ++stats.framesFailed;
        return stats;
    }
}

}
