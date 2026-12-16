#include "GPlatform/Timeline/PlaybackController.hpp"

#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdlib>

int main()
{
    using namespace GPlatform::Timeline;
    using namespace std::chrono_literals;

    TimelineEngine timeline;
    assert(timeline.SetDuration(10 * TicksPerSecond));
    assert(timeline.SetRange(2 * TicksPerSecond, 8 * TicksPerSecond));
    const auto video = timeline.AddTrack(TrackType::Video, "Video");
    assert(video);
    assert(timeline.AddClip(*video, "video-asset", 0, 10 * TicksPerSecond, 0));

    const bool hadUndoBeforePlayback = timeline.CanUndo();
    PlaybackController playback(timeline);
    assert(playback.SetRate(2.0));
    assert(playback.Play());
    auto initial = playback.Snapshot();
    assert(initial.state == PlaybackState::Playing);
    assert(initial.position == 2 * TicksPerSecond);
    assert(initial.activeClips.size() == 1);

    const auto start = PlaybackController::Clock::now();
    auto advanced = playback.AdvanceTo(start + 1500ms);
    assert(advanced.state == PlaybackState::Playing);
    assert(std::llabs(advanced.position - (5 * TicksPerSecond)) <= 100000);
    assert(timeline.Snapshot().playhead == advanced.position);

    advanced = playback.AdvanceTo(start + 1750ms);
    assert(std::llabs(advanced.position - (5 * TicksPerSecond + 5000000LL)) <= 2);

    playback.Pause();
    const auto paused = playback.Snapshot();
    assert(paused.state == PlaybackState::Paused);
    assert(!playback.Snapshot().activeClips.empty());

    assert(playback.Seek(6 * TicksPerSecond));
    assert(playback.Snapshot().position == 6 * TicksPerSecond);
    playback.SetLooping(true);
    assert(playback.Play());
    const auto loopStart = PlaybackController::Clock::now();
    auto looped = playback.AdvanceTo(loopStart + 1500ms);
    assert(looped.state == PlaybackState::Playing);
    assert(std::llabs(looped.position - (3 * TicksPerSecond)) <= 100000);

    playback.SetLooping(false);
    const auto endStart = PlaybackController::Clock::now();
    auto ended = playback.AdvanceTo(loopStart + 3000ms);
    assert(ended.state == PlaybackState::Ended);
    assert(ended.position == 8 * TicksPerSecond);
    assert(ended.activeClips.empty());

    playback.Stop();
    const auto stopped = playback.Snapshot();
    assert(stopped.state == PlaybackState::Stopped);
    assert(stopped.position == 2 * TicksPerSecond);
    assert(playback.Seek(4 * TicksPerSecond));
    assert(playback.Play());
    assert(playback.Snapshot().position == 4 * TicksPerSecond);
    playback.Stop();

    // Frame-accurate seek uses the timeline's rational frame rate.
    assert(playback.SeekFrame(150));
    assert(playback.Snapshot().position == 5 * TicksPerSecond);
    assert(playback.BeginScrub());
    assert(playback.Snapshot().state == PlaybackState::Paused);
    const auto scrubStart = PlaybackController::Clock::now();
    const auto frozen = playback.AdvanceTo(scrubStart + 2s);
    assert(frozen.state == PlaybackState::Paused);
    assert(frozen.position == 5 * TicksPerSecond);
    assert(playback.ScrubTo(5 * TicksPerSecond + 123456, true));
    assert(playback.Snapshot().position == 5 * TicksPerSecond);
    assert(playback.ScrubToFrame(180));
    assert(playback.Snapshot().position == 6 * TicksPerSecond);
    assert(!playback.ScrubTo(9 * TicksPerSecond));
    assert(playback.EndScrub(false));
    assert(playback.Snapshot().state == PlaybackState::Paused);
    assert(!playback.EndScrub());

    assert(playback.Seek(4 * TicksPerSecond));
    assert(playback.Play());
    assert(playback.BeginScrub());
    assert(playback.ScrubTo(6 * TicksPerSecond));
    assert(playback.EndScrub(true));
    assert(playback.Snapshot().state == PlaybackState::Playing);
    assert(playback.Snapshot().position == 6 * TicksPerSecond);
    playback.Pause();
    playback.Stop();
    assert(!playback.SetRate(0.0));
    assert(!playback.Seek(9 * TicksPerSecond));

    // Clock ticks are transient state: advancing playback must not pollute undo.
    assert(timeline.CanUndo() == hadUndoBeforePlayback);
    const auto beforeUndo = timeline.Snapshot();
    assert(beforeUndo.playhead == 2 * TicksPerSecond);

    TimelineEngine restoredTimeline;
    assert(restoredTimeline.SetDuration(10 * TicksPerSecond));
    assert(restoredTimeline.SetPlayhead(5 * TicksPerSecond));
    PlaybackController restoredPlayback(restoredTimeline);
    assert(restoredPlayback.Snapshot().state == PlaybackState::Stopped);
    assert(restoredPlayback.Snapshot().position == 5 * TicksPerSecond);
    return 0;
}
