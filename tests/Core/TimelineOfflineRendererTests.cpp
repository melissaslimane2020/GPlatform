#include "GPlatform/Timeline/TimelineOfflineRenderer.hpp"
#include "GPlatform/Timeline/TimelineSerializer.hpp"

#include <cassert>
#include <cstddef>
#include <filesystem>
#include <vector>

using namespace GPlatform;
using namespace GPlatform::Timeline;

namespace {
Media::DecodedSample Solid(unsigned char b, unsigned char g, unsigned char r, Tick pts) {
    Media::DecodedSample frame;
    frame.kind = Media::DecoderStreamKind::Video;
    frame.presentationTime = pts;
    frame.duration = TicksPerSecond / 30;
    frame.width = 2;
    frame.height = 2;
    frame.strideBytes = 8;
    frame.data.resize(16);
    for (std::size_t i = 0; i < frame.data.size(); i += 4) {
        frame.data[i] = static_cast<std::byte>(b);
        frame.data[i + 1] = static_cast<std::byte>(g);
        frame.data[i + 2] = static_cast<std::byte>(r);
        frame.data[i + 3] = std::byte{255};
    }
    return frame;
}
}

int main() {
    TimelineEngine timeline;
    assert(timeline.SetDuration(2 * TicksPerSecond));
    const auto lower = timeline.AddTrack(TrackType::Video, "V1");
    const auto upper = timeline.AddTrack(TrackType::Video, "V2");
    assert(lower && upper);
    const auto outgoing = timeline.AddClip(*lower, "outgoing", 0, 2 * TicksPerSecond, 0);
    const auto incoming = timeline.AddClip(*upper, "incoming", 0, 2 * TicksPerSecond, 0);
    assert(outgoing && incoming);
    const auto transitionId = timeline.AddTransition(*outgoing, *incoming,
        TicksPerSecond / 2, TicksPerSecond, TimelineTransitionType::CrossDissolve);
    assert(transitionId);
    const auto active = timeline.EvaluateTransitions(TicksPerSecond);
    assert(active.size() == 1 && active.front().progress > 0.49 && active.front().progress < 0.51);
    assert(!timeline.AddTransition(*outgoing, *incoming, 0, 0, TimelineTransitionType::CrossDissolve));
    assert(!timeline.AddTransition(*outgoing, *incoming, 0, TicksPerSecond, static_cast<TimelineTransitionType>(255)));
    assert(!timeline.AddTransition(*outgoing, *incoming, 3 * TicksPerSecond / 4,
        TicksPerSecond / 2, TimelineTransitionType::CrossDissolve));
    assert(timeline.Undo());
    assert(timeline.Snapshot().transitions.empty());
    assert(timeline.Redo());
    assert(timeline.EvaluateTransitions(TicksPerSecond).size() == 1);

    const auto persistence = std::filesystem::temp_directory_path() / "gplatform-transition-roundtrip.gtimeline";
    assert(TimelineSerializer::Save(timeline, persistence));
    TimelineEngine restored;
    assert(TimelineSerializer::Load(restored, persistence));
    const auto restoredState = restored.Snapshot();
    assert(restoredState.transitions.size() == 1);
    assert(restoredState.transitions.front().id == *transitionId);
    assert(restored.EvaluateTransitions(TicksPerSecond).size() == 1);
    std::error_code ignored;
    std::filesystem::remove(persistence, ignored);

    TimelineVideoCompositionRuntime composition;
    TimelineVisualEffectsEngine evaluator(composition);
    const auto provider = [&](const ActiveClip& clip, Media::DecodedSample& frame) {
        frame = clip.clip.id == *outgoing ? Solid(0, 0, 255, clip.sourcePosition)
                                          : Solid(255, 0, 0, clip.sourcePosition);
        return true;
    };
    std::vector<TimelineVisualEffect> effects;
    Media::DecodedSample preview;
    assert(evaluator.EvaluateTimelineFrame(restored, TicksPerSecond, provider, effects, preview));
    assert(preview.presentationTime == TicksPerSecond);
    const auto previewBlue = std::to_integer<unsigned char>(preview.data[0]);
    const auto previewRed = std::to_integer<unsigned char>(preview.data[2]);
    assert(previewBlue >= 120 && previewBlue <= 135);
    assert(previewRed >= 120 && previewRed <= 135);

    TimelineOfflineRenderer renderer(composition);
    OfflineTimelineRenderConfig config;
    config.start = 0;
    config.end = 2 * TicksPerSecond;
    std::uint64_t consumed = 0;
    bool sawTransitionFrame = false;
    const auto stats = renderer.Render(restored, config, provider,
        [&](std::uint64_t, Tick pts, const Media::DecodedSample& frame) {
            ++consumed;
            if (pts == TicksPerSecond) {
                sawTransitionFrame = true;
                assert(frame.presentationTime == pts);
                assert(frame.data == preview.data);
            }
            return true;
        });
    assert(stats.completed && stats.framesRendered == 60 && consumed == 60);
    assert(sawTransitionFrame);

    bool cancelled = false;
    const auto cancelledStats = renderer.Render(restored, config, provider,
        [](std::uint64_t, Tick, const Media::DecodedSample&) { return true; },
        [&]() { cancelled = true; return true; });
    assert(!cancelledStats.completed && cancelled && cancelledStats.framesRendered == 0);

    assert(restored.RemoveClip(*outgoing));
    assert(restored.Snapshot().transitions.empty());
    return 0;
}
