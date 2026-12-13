#include "GPlatform/Timeline/PlaybackController.hpp"

#include <cassert>
#include <chrono>
#include <cmath>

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

    PlaybackController playback(timeline);
    assert(!playback.Play() == false);
    auto initial = playback.Snapshot();
    assert(initial.state == PlaybackState::Playing);
    assert(initial.position == 2 * TicksPerSecond);
    assert(initial.activeClips.size() == 1);

    const auto start = PlaybackController::Clock::now();
    auto advanced = playback.AdvanceTo(start + 1500ms);
    assert(advanced.state == PlaybackState::Playing);
    assert(std::llabs(advanced.position - (3 * TicksPerSecond + 5000000LL)) <= 2);
    assert(timeline.Snapshot().playhead == advanced.position);

    assert(playback.SetRate(2.0));
    advanced = playback.AdvanceTo(start + 1750ms);
    assert(std::llabs(advanced.position - (4 * TicksPerSecond)) <= 2);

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
    assert(looped.position == 3 * TicksPerSecond);

    playback.SetLooping(false);
    const auto endStart = PlaybackController::Clock::now();
    auto ended = playback.AdvanceTo(endStart + 3000ms);
    assert(ended.state == PlaybackState::Ended);
    assert(ended.position == 8 * TicksPerSecond);
    assert(ended.activeClips.empty());

    playback.Stop();
    const auto stopped = playback.Snapshot();
    assert(stopped.state == PlaybackState::Stopped);
    assert(stopped.position == 2 * TicksPerSecond);
    assert(!playback.SetRate(0.0));
    assert(!playback.Seek(9 * TicksPerSecond));

    // Clock ticks are transient state: advancing playback must not pollute undo.
    assert(timeline.CanUndo());
    const auto beforeUndo = timeline.Snapshot();
    assert(beforeUndo.playhead == 2 * TicksPerSecond);
    return 0;
}
