#include "GPlatform/Timeline/TimelineEngine.hpp"
#include "GPlatform/Timeline/TimelineSerializer.hpp"

#include <cassert>
#include <cstdlib>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>

int main()
{
    using namespace GPlatform::Timeline;

    const auto ntsc = FrameRate::Create(60000, 2002);
    assert(ntsc && ntsc->numerator == 30000 && ntsc->denominator == 1001);
    const auto frameTime = ntsc->FrameToTicks(30000);
    assert(frameTime && std::llabs(*frameTime - 10'010'000'000LL) <= 1);
    const auto roundTrip = ntsc->TicksToFrame(*frameTime);
    assert(roundTrip && *roundTrip == 30000);

    TimelineEngine timeline;
    assert(timeline.SetName("Editorial"));
    assert(timeline.SetFrameRate(*ntsc));
    assert(timeline.SetDuration(60 * TicksPerSecond));

    const auto videoTrack = timeline.AddTrack(TrackType::Video, "V1");
    const auto overlayTrack = timeline.AddTrack(TrackType::Overlay, "V2");
    const auto audioTrack = timeline.AddTrack(TrackType::Audio, "A1");
    assert(videoTrack && overlayTrack && audioTrack);

    const auto baseClip = timeline.AddClip(*videoTrack, "asset-video", 0,
        12 * TicksPerSecond, 0);
    const auto overlayClip = timeline.AddClip(*overlayTrack, "asset-image", 0,
        4 * TicksPerSecond, 2 * TicksPerSecond);
    const auto audioClip = timeline.AddClip(*audioTrack, "asset-audio", 0,
        20 * TicksPerSecond, 0);
    assert(baseClip && overlayClip && audioClip);

    auto active = timeline.Evaluate(3 * TicksPerSecond);
    assert(active.size() == 3);
    assert(active.front().track.order < active.back().track.order);

    AutomationLane opacity;
    opacity.property = ClipProperty::Opacity;
    opacity.keys = {
        {0, 0.0, Interpolation::EaseIn},
        {2 * TicksPerSecond, 1.0, Interpolation::Linear}
    };
    assert(timeline.SetAutomation(*overlayClip, opacity));
    const auto evaluated = opacity.Evaluate(TicksPerSecond);
    assert(evaluated && std::abs(*evaluated - 0.5) < 0.0001);

    const auto split = timeline.SplitClip(*baseClip, 5 * TicksPerSecond);
    assert(split);
    active = timeline.Evaluate(6 * TicksPerSecond);
    assert(active.size() == 3);

    assert(timeline.MoveClip(*overlayClip, *videoTrack, 3 * TicksPerSecond));
    assert(timeline.Undo());
    active = timeline.Evaluate(3 * TicksPerSecond);
    assert(active.size() == 3);
    assert(timeline.Redo());
    active = timeline.Evaluate(3 * TicksPerSecond);
    assert(active.size() == 3);

    assert(timeline.SetTrackState(*audioTrack, true, true, true, false, 1.0f, 0.0f, false));
    active = timeline.Evaluate(3 * TicksPerSecond);
    assert(active.size() == 2);

    assert(!timeline.AddClip(*audioTrack, "invalid", 10, 10, 0));
    assert(!timeline.SetPlayhead(-1));
    assert(!timeline.SetDuration(-1));
    assert(timeline.SetTrackState(*overlayTrack, true, true, false, false, 1.0f, 0.0f, true));
    assert(!timeline.RenameTrack(*overlayTrack, "locked"));
    assert(timeline.SetTrackState(*overlayTrack, true, true, false, false, 1.0f, 0.0f, false));
    assert(timeline.RenameTrack(*overlayTrack, "Overlay"));

    const auto snapshot = timeline.Snapshot();
    assert(snapshot.tracks.size() == 3);
    assert(snapshot.clips.size() == 4);
    assert(snapshot.frameRate.numerator == 30000 && snapshot.frameRate.denominator == 1001);

    const auto persistencePath = std::filesystem::temp_directory_path() / "gplatform-timeline-roundtrip.gtimeline";
    assert(TimelineSerializer::Save(timeline, persistencePath));
    TimelineEngine restored;
    assert(TimelineSerializer::Load(restored, persistencePath));
    const auto restoredState = restored.Snapshot();
    assert(restoredState.name == snapshot.name);
    assert(restoredState.frameRate.numerator == snapshot.frameRate.numerator);
    assert(restoredState.frameRate.denominator == snapshot.frameRate.denominator);
    assert(restoredState.duration == snapshot.duration);
    assert(restoredState.tracks.size() == snapshot.tracks.size());
    assert(restoredState.clips.size() == snapshot.clips.size());
    assert(restoredState.clips[1].automation.size() == snapshot.clips[1].automation.size());
    assert(restoredState.clips[1].automation[0].keys.size() == 2);
    assert(restoredState.tracks[2].muted == snapshot.tracks[2].muted);
    assert(!restored.CanUndo()); // loading starts a fresh edit-history boundary

    const auto stateBeforeCorruptLoad = restored.Snapshot();
    {
        std::ofstream corrupt(persistencePath, std::ios::binary | std::ios::trunc);
        const char invalidHeader[] = "not-a-timeline";
        corrupt.write(invalidHeader, sizeof(invalidHeader));
    }
    assert(!TimelineSerializer::Load(restored, persistencePath));
    assert(restored.Snapshot().id == stateBeforeCorruptLoad.id);
    std::error_code removeError;
    std::filesystem::remove(persistencePath, removeError);
    return 0;
}
