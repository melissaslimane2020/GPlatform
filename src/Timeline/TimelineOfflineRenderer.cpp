#include "GPlatform/Timeline/TimelineOfflineRenderer.hpp"

#include <algorithm>
#include <cmath>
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
        TimelineEngine frozenTimeline;
        if (!frozenTimeline.ReplaceState(state)) { stats.framesFailed = 1; return stats; }
        const Tick end = config.end == 0 ? state.duration : config.end;
        if (!state.frameRate.IsValid() || end <= config.start ||
            (state.duration > 0 && end > state.duration)) {
            stats.framesFailed = 1;
            return stats;
        }
        const long double ticksPerFrameDenominator =
            static_cast<long double>(TicksPerSecond) * state.frameRate.denominator;
        const long double firstValue = std::ceil(
            static_cast<long double>(config.start) * state.frameRate.numerator / ticksPerFrameDenominator);
        const long double endValue = std::ceil(
            static_cast<long double>(end) * state.frameRate.numerator / ticksPerFrameDenominator);
        if (!std::isfinite(firstValue) || !std::isfinite(endValue) || firstValue < 0.0L ||
            endValue <= firstValue || endValue > static_cast<long double>(std::numeric_limits<std::uint64_t>::max()) ||
            endValue - firstValue > 100000000.0L) {
            stats.framesFailed = 1;
            return stats;
        }
        const auto firstFrame = static_cast<std::uint64_t>(firstValue);
        const auto endFrame = static_cast<std::uint64_t>(endValue);
        for (std::uint64_t frameIndex = firstFrame; frameIndex < endFrame; ++frameIndex) {
            if (cancel && cancel()) return stats;
            const auto pts = state.frameRate.FrameToTicks(frameIndex);
            if (!pts || *pts < config.start || *pts >= end) continue;
            Media::DecodedSample frame;
            if (!m_evaluator.EvaluateTimelineFrame(frozenTimeline, *pts, frameProvider,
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
