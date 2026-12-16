#include "GPlatform/Timeline/TimelineEngine.hpp"

#include <algorithm>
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

    // Per-clip audio fade envelopes use independent automation lanes,
    // retain their selected curve and reject invalid track/duration requests.
    assert(timeline.SetAudioFadeIn(*audioClip, 2 * TicksPerSecond, Interpolation::EaseIn));
    assert(timeline.SetAudioFadeOut(*audioClip, 4 * TicksPerSecond, Interpolation::EaseOut));
    auto fadeState = timeline.Snapshot();
    const auto fadedClip = std::find_if(fadeState.clips.begin(), fadeState.clips.end(),
        [&](const Clip& clip) { return clip.id == *audioClip; });
    assert(fadedClip != fadeState.clips.end());
    const auto fadeInLane = std::find_if(fadedClip->automation.begin(), fadedClip->automation.end(),
        [](const AutomationLane& lane) { return lane.property == ClipProperty::AudioFadeIn; });
    const auto fadeOutLane = std::find_if(fadedClip->automation.begin(), fadedClip->automation.end(),
        [](const AutomationLane& lane) { return lane.property == ClipProperty::AudioFadeOut; });
    assert(fadeInLane != fadedClip->automation.end() && fadeOutLane != fadedClip->automation.end());
    assert(std::abs(*fadeInLane->Evaluate(TicksPerSecond) - 0.25) < 0.0001);
    assert(std::abs(*fadeOutLane->Evaluate(18 * TicksPerSecond) - 0.75) < 0.0001);
    assert(!timeline.SetAudioFadeIn(*overlayClip, TicksPerSecond));
    assert(!timeline.SetAudioFadeOut(*audioClip, 21 * TicksPerSecond));
    assert(timeline.ClearAudioFades(*audioClip));
    assert(timeline.SetAudioFadeIn(*audioClip, 2 * TicksPerSecond));
    assert(timeline.SetAudioFadeOut(*audioClip, 4 * TicksPerSecond));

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

    // Blade/split is one atomic, reversible edit. Verify source continuity,
    // timeline adjacency, and exact restoration across undo/redo.
    TimelineEngine bladeTimeline;
    assert(bladeTimeline.SetDuration(20 * TicksPerSecond));
    const auto bladeTrack = bladeTimeline.AddTrack(TrackType::Video, "Blade");
    assert(bladeTrack);
    const auto bladeSource = bladeTimeline.AddClip(*bladeTrack, "blade-source",
        2 * TicksPerSecond, 12 * TicksPerSecond, 3 * TicksPerSecond);
    assert(bladeSource);
    AutomationLane bladeOpacity;
    bladeOpacity.property = ClipProperty::Opacity;
    bladeOpacity.keys = {
        {0, 0.0, Interpolation::Linear},
        {4 * TicksPerSecond, 0.5, Interpolation::Linear},
        {8 * TicksPerSecond, 1.0, Interpolation::Linear}
    };
    assert(bladeTimeline.SetAutomation(*bladeSource, bladeOpacity));
    const auto bladeSplitAt = 8 * TicksPerSecond;
    const auto bladeRight = bladeTimeline.SplitClip(*bladeSource, bladeSplitAt);
    assert(bladeRight);
    auto bladeState = bladeTimeline.Snapshot();
    assert(bladeState.clips.size() == 2);
    const auto bladeLeftState = std::find_if(bladeState.clips.begin(), bladeState.clips.end(),
        [&](const Clip& clip) { return clip.id == *bladeSource; });
    const auto bladeRightState = std::find_if(bladeState.clips.begin(), bladeState.clips.end(),
        [&](const Clip& clip) { return clip.id == *bladeRight; });
    assert(bladeLeftState != bladeState.clips.end() && bladeRightState != bladeState.clips.end());
    assert(bladeLeftState->timelineStart == 3 * TicksPerSecond);
    assert(bladeLeftState->TimelineEnd() == std::optional<Tick>(bladeSplitAt));
    assert(bladeRightState->timelineStart == bladeSplitAt);
    assert(bladeLeftState->sourceIn == 2 * TicksPerSecond);
    assert(bladeLeftState->sourceOut == 7 * TicksPerSecond);
    assert(bladeRightState->sourceIn == 7 * TicksPerSecond);
    assert(bladeRightState->sourceOut == 12 * TicksPerSecond);
    assert(bladeTimeline.Undo());
    bladeState = bladeTimeline.Snapshot();
    assert(bladeState.clips.size() == 1);
    const auto restoredBlade = bladeState.clips.front();
    assert(restoredBlade.id == *bladeSource);
    assert(restoredBlade.sourceIn == 2 * TicksPerSecond);
    assert(restoredBlade.sourceOut == 12 * TicksPerSecond);
    assert(restoredBlade.automation.size() == 1);
    assert(restoredBlade.automation.front().keys.size() == 3);
    assert(bladeTimeline.Redo());
    bladeState = bladeTimeline.Snapshot();
    assert(bladeState.clips.size() == 2);
    assert(!bladeTimeline.SplitClip(*bladeSource, bladeSplitAt)); // already split boundary
    assert(bladeTimeline.SetTrackState(*bladeTrack, true, true, false, false, 1.0f, 0.0f, true));
    assert(!bladeTimeline.SplitClip(*bladeSource, 5 * TicksPerSecond)); // locked track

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

    // Ripple trim keeps source bounds authoritative and closes only the gap
    // immediately after the edited clip on the same track.
    TimelineEngine rippleTimeline;
    assert(rippleTimeline.SetDuration(30 * TicksPerSecond));
    const auto rippleTrack = rippleTimeline.AddTrack(TrackType::Video, "Ripple");
    assert(rippleTrack);
    const auto first = rippleTimeline.AddClip(*rippleTrack, "source-a", 0,
        10 * TicksPerSecond, 0);
    const auto second = rippleTimeline.AddClip(*rippleTrack, "source-b", 0,
        5 * TicksPerSecond, 10 * TicksPerSecond);
    assert(first && second);
    assert(rippleTimeline.RippleTrimClip(*first, 0, 8 * TicksPerSecond, true));
    auto rippleState = rippleTimeline.Snapshot();
    const auto secondAfterTrim = std::find_if(rippleState.clips.begin(), rippleState.clips.end(),
        [&](const Clip& clip) { return clip.id == *second; });
    assert(secondAfterTrim != rippleState.clips.end());
    assert(secondAfterTrim->timelineStart == 8 * TicksPerSecond);
    const auto firstAfterTrim = std::find_if(rippleState.clips.begin(), rippleState.clips.end(),
        [&](const Clip& clip) { return clip.id == *first; });
    assert(firstAfterTrim != rippleState.clips.end());
    assert(firstAfterTrim->sourceOut == 8 * TicksPerSecond);
    assert(rippleTimeline.Undo());
    rippleState = rippleTimeline.Snapshot();
    const auto secondAfterUndo = std::find_if(rippleState.clips.begin(), rippleState.clips.end(),
        [&](const Clip& clip) { return clip.id == *second; });
    assert(secondAfterUndo != rippleState.clips.end());
    assert(secondAfterUndo->timelineStart == 10 * TicksPerSecond);
    assert(rippleTimeline.Redo());

    // Leading ripple trim advances source-in while preserving timeline start,
    // and removes the same amount from following clip positions.
    TimelineEngine leadingTrimTimeline;
    assert(leadingTrimTimeline.SetDuration(30 * TicksPerSecond));
    const auto leadingTrack = leadingTrimTimeline.AddTrack(TrackType::Video, "Leading");
    assert(leadingTrack);
    const auto leading = leadingTrimTimeline.AddClip(*leadingTrack, "source-c", 0,
        10 * TicksPerSecond, 0);
    const auto afterLeading = leadingTrimTimeline.AddClip(*leadingTrack, "source-d", 0,
        5 * TicksPerSecond, 10 * TicksPerSecond);
    assert(leading && afterLeading);
    AutomationLane leadingAutomation;
    leadingAutomation.property = ClipProperty::Opacity;
    leadingAutomation.keys = {
        {0, 0.0, Interpolation::Linear},
        {2 * TicksPerSecond, 0.5, Interpolation::Linear},
        {8 * TicksPerSecond, 1.0, Interpolation::Linear}
    };
    assert(leadingTrimTimeline.SetAutomation(*leading, leadingAutomation));
    assert(leadingTrimTimeline.RippleTrimClip(*leading, 2 * TicksPerSecond,
        10 * TicksPerSecond, true));
    const auto leadingState = leadingTrimTimeline.Snapshot();
    const auto trimmedLeading = std::find_if(leadingState.clips.begin(), leadingState.clips.end(),
        [&](const Clip& clip) { return clip.id == *leading; });
    const auto shiftedFollowing = std::find_if(leadingState.clips.begin(), leadingState.clips.end(),
        [&](const Clip& clip) { return clip.id == *afterLeading; });
    assert(trimmedLeading != leadingState.clips.end() && trimmedLeading->sourceIn == 2 * TicksPerSecond);
    assert(trimmedLeading->automation.size() == 1);
    assert(trimmedLeading->automation[0].keys.size() == 2);
    assert(trimmedLeading->automation[0].keys.front().position == 0);
    assert(shiftedFollowing != leadingState.clips.end());
    assert(shiftedFollowing->timelineStart == 8 * TicksPerSecond);
    assert(!leadingTrimTimeline.RippleTrimClip(*leading, 0, 10 * TicksPerSecond, true));

    // Ripple delete closes the removed clip interval only on its own track.
    TimelineEngine deleteTimeline;
    assert(deleteTimeline.SetDuration(20 * TicksPerSecond));
    const auto deleteTrack = deleteTimeline.AddTrack(TrackType::Video, "Delete");
    const auto otherTrack = deleteTimeline.AddTrack(TrackType::Video, "Unaffected");
    assert(deleteTrack && otherTrack);
    const auto deleteTarget = deleteTimeline.AddClip(*deleteTrack, "delete-me", 0,
        3 * TicksPerSecond, 2 * TicksPerSecond);
    const auto deleteFollowing = deleteTimeline.AddClip(*deleteTrack, "following", 0,
        4 * TicksPerSecond, 8 * TicksPerSecond);
    const auto unaffected = deleteTimeline.AddClip(*otherTrack, "other-track", 0,
        4 * TicksPerSecond, 8 * TicksPerSecond);
    assert(deleteTarget && deleteFollowing && unaffected);
    assert(deleteTimeline.SetPlayhead(9 * TicksPerSecond));
    assert(deleteTimeline.RippleDeleteClip(*deleteTarget));
    auto deletedState = deleteTimeline.Snapshot();
    const auto shifted = std::find_if(deletedState.clips.begin(), deletedState.clips.end(),
        [&](const Clip& clip) { return clip.id == *deleteFollowing; });
    const auto untouched = std::find_if(deletedState.clips.begin(), deletedState.clips.end(),
        [&](const Clip& clip) { return clip.id == *unaffected; });
    assert(shifted != deletedState.clips.end() && shifted->timelineStart == 5 * TicksPerSecond);
    assert(untouched != deletedState.clips.end() && untouched->timelineStart == 8 * TicksPerSecond);
    assert(deletedState.playhead == 6 * TicksPerSecond);
    assert(deleteTimeline.Undo());
    deletedState = deleteTimeline.Snapshot();
    assert(deletedState.clips.size() == 3);
    assert(deleteTimeline.Redo());

    // Insert edit splits a crossing clip, shifts later clips and advances the playhead.
    TimelineEngine insertTimeline;
    assert(insertTimeline.SetDuration(20 * TicksPerSecond));
    const auto insertTrack = insertTimeline.AddTrack(TrackType::Video, "Insert");
    assert(insertTrack);
    const auto crossing = insertTimeline.AddClip(*insertTrack, "crossing", 0,
        10 * TicksPerSecond, 0);
    const auto later = insertTimeline.AddClip(*insertTrack, "later", 0,
        3 * TicksPerSecond, 12 * TicksPerSecond);
    assert(crossing && later);
    assert(insertTimeline.SetPlayhead(5 * TicksPerSecond));
    const auto inserted = insertTimeline.InsertClipAt(*insertTrack, "inserted", 0,
        2 * TicksPerSecond, 5 * TicksPerSecond);
    assert(inserted);
    const auto insertState = insertTimeline.Snapshot();
    assert(insertState.duration == 22 * TicksPerSecond);
    assert(insertState.playhead == 7 * TicksPerSecond);
    const auto insertedClip = std::find_if(insertState.clips.begin(), insertState.clips.end(),
        [&](const Clip& clip) { return clip.id == *inserted; });
    const auto movedLater = std::find_if(insertState.clips.begin(), insertState.clips.end(),
        [&](const Clip& clip) { return clip.id == *later; });
    const auto rightOfSplit = std::find_if(insertState.clips.begin(), insertState.clips.end(),
        [&](const Clip& clip) { return clip.assetId == "crossing" && clip.timelineStart == 7 * TicksPerSecond; });
    assert(insertedClip != insertState.clips.end() && insertedClip->timelineStart == 5 * TicksPerSecond);
    assert(movedLater != insertState.clips.end() && movedLater->timelineStart == 14 * TicksPerSecond);
    assert(rightOfSplit != insertState.clips.end() && rightOfSplit->sourceIn == 5 * TicksPerSecond);
    assert(insertTimeline.Undo());
    assert(insertTimeline.Snapshot().clips.size() == 2);

    // Overwrite edit replaces only the covered interval and preserves both
    // outside portions of a source clip as independent timeline segments.
    TimelineEngine overwriteTimeline;
    assert(overwriteTimeline.SetDuration(20 * TicksPerSecond));
    const auto overwriteTrack = overwriteTimeline.AddTrack(TrackType::Video, "Overwrite");
    assert(overwriteTrack);
    const auto overwritten = overwriteTimeline.AddClip(*overwriteTrack, "original", 0,
        10 * TicksPerSecond, 0);
    assert(overwritten);
    const auto overwriteId = overwriteTimeline.OverwriteClipAt(*overwriteTrack, "replacement", 0,
        4 * TicksPerSecond, 3 * TicksPerSecond);
    assert(overwriteId);
    const auto overwriteState = overwriteTimeline.Snapshot();
    assert(overwriteState.clips.size() == 3);
    const auto leftPart = std::find_if(overwriteState.clips.begin(), overwriteState.clips.end(),
        [&](const Clip& clip) { return clip.id == *overwritten; });
    const auto rightPart = std::find_if(overwriteState.clips.begin(), overwriteState.clips.end(),
        [&](const Clip& clip) { return clip.assetId == "original" && clip.timelineStart == 7 * TicksPerSecond; });
    const auto replacementPart = std::find_if(overwriteState.clips.begin(), overwriteState.clips.end(),
        [&](const Clip& clip) { return clip.id == *overwriteId; });
    assert(leftPart != overwriteState.clips.end() && leftPart->sourceOut == 3 * TicksPerSecond);
    assert(rightPart != overwriteState.clips.end() && rightPart->sourceIn == 7 * TicksPerSecond);
    assert(replacementPart != overwriteState.clips.end() && replacementPart->timelineStart == 3 * TicksPerSecond);
    assert(overwriteTimeline.Undo());
    assert(overwriteTimeline.Snapshot().clips.size() == 1);

    // Slip preserves timeline placement and duration while changing source range.
    TimelineEngine slipTimeline;
    assert(slipTimeline.SetDuration(20 * TicksPerSecond));
    const auto slipTrack = slipTimeline.AddTrack(TrackType::Video, "Slip");
    assert(slipTrack);
    const auto slipped = slipTimeline.AddClip(*slipTrack, "slip-source", 2 * TicksPerSecond,
        8 * TicksPerSecond, 3 * TicksPerSecond);
    assert(slipped);
    const auto slipBefore = slipTimeline.Snapshot().clips.front();
    assert(slipTimeline.SlipClip(*slipped, TicksPerSecond));
    const auto slipAfter = slipTimeline.Snapshot().clips.front();
    assert(slipAfter.sourceIn == 3 * TicksPerSecond && slipAfter.sourceOut == 9 * TicksPerSecond);
    assert(slipAfter.timelineStart == slipBefore.timelineStart && slipAfter.Duration() == slipBefore.Duration());
    assert(slipTimeline.Undo());
    assert(slipTimeline.Snapshot().clips.front().sourceIn == slipBefore.sourceIn);

    // Roll moves a contiguous edit point while preserving the pair's total duration.
    TimelineEngine rollTimeline;
    assert(rollTimeline.SetDuration(20 * TicksPerSecond));
    const auto rollTrack = rollTimeline.AddTrack(TrackType::Video, "Roll");
    assert(rollTrack);
    const auto rollLeft = rollTimeline.AddClip(*rollTrack, "roll-left", 0, 5 * TicksPerSecond, 0);
    const auto rollRight = rollTimeline.AddClip(*rollTrack, "roll-right", 0, 5 * TicksPerSecond, 5 * TicksPerSecond);
    assert(rollLeft && rollRight);
    assert(rollTimeline.RollEdit(*rollLeft, *rollRight, TicksPerSecond));
    auto rollState = rollTimeline.Snapshot();
    auto rollLeftState = std::find_if(rollState.clips.begin(), rollState.clips.end(), [&](const Clip& c) { return c.id == *rollLeft; });
    auto rollRightState = std::find_if(rollState.clips.begin(), rollState.clips.end(), [&](const Clip& c) { return c.id == *rollRight; });
    assert(rollLeftState != rollState.clips.end() && rollRightState != rollState.clips.end());
    assert(rollLeftState->TimelineEnd() == std::optional<Tick>(6 * TicksPerSecond));
    assert(rollRightState->timelineStart == 6 * TicksPerSecond && rollRightState->sourceIn == TicksPerSecond);
    assert(rollTimeline.Undo());

    // Slide moves a middle clip while retaining the first and final sequence boundaries.
    TimelineEngine slideTimeline;
    assert(slideTimeline.SetDuration(20 * TicksPerSecond));
    const auto slideTrack = slideTimeline.AddTrack(TrackType::Video, "Slide");
    assert(slideTrack);
    const auto slidePrevious = slideTimeline.AddClip(*slideTrack, "slide-a", 0, 5 * TicksPerSecond, 0);
    const auto slideMiddle = slideTimeline.AddClip(*slideTrack, "slide-b", 0, 4 * TicksPerSecond, 5 * TicksPerSecond);
    const auto slideNext = slideTimeline.AddClip(*slideTrack, "slide-c", 0, 6 * TicksPerSecond, 9 * TicksPerSecond);
    assert(slidePrevious && slideMiddle && slideNext);
    assert(slideTimeline.SlideClip(*slideMiddle, TicksPerSecond));
    const auto slideState = slideTimeline.Snapshot();
    const auto findSlide = [&](const std::string& id) -> const Clip& {
        return *std::find_if(slideState.clips.begin(), slideState.clips.end(), [&](const Clip& c) { return c.id == id; });
    };
    assert(findSlide(*slidePrevious).TimelineEnd() == std::optional<Tick>(6 * TicksPerSecond));
    assert(findSlide(*slideMiddle).timelineStart == 6 * TicksPerSecond);
    assert(findSlide(*slideNext).timelineStart == 10 * TicksPerSecond);
    assert(findSlide(*slideNext).sourceIn == TicksPerSecond);
    assert(slideTimeline.Undo());
    assert(slideTimeline.Redo());
    assert(slideTimeline.Snapshot().clips.size() == 3);
    assert(!slideTimeline.SlideClip(*slideMiddle, 20 * TicksPerSecond));

    // Slip rejects source ranges before zero and leaves the timeline unchanged.
    const auto invalidSlipBefore = slipTimeline.Snapshot();
    assert(!slipTimeline.SlipClip(*slipped, -10 * TicksPerSecond));
    const auto invalidSlipAfter = slipTimeline.Snapshot();
    assert(invalidSlipAfter.clips.front().sourceIn == invalidSlipBefore.clips.front().sourceIn);
    assert(invalidSlipAfter.clips.front().timelineStart == invalidSlipBefore.clips.front().timelineStart);

    // Roll rejects non-contiguous pairs without partially mutating either clip.
    TimelineEngine invalidRollTimeline;
    assert(invalidRollTimeline.SetDuration(20 * TicksPerSecond));
    const auto invalidRollTrack = invalidRollTimeline.AddTrack(TrackType::Video, "Invalid roll");
    assert(invalidRollTrack);
    const auto invalidRollLeft = invalidRollTimeline.AddClip(*invalidRollTrack, "left", 0, 4 * TicksPerSecond, 0);
    const auto invalidRollRight = invalidRollTimeline.AddClip(*invalidRollTrack, "right", 0, 4 * TicksPerSecond, 5 * TicksPerSecond);
    assert(invalidRollLeft && invalidRollRight);
    const auto invalidRollBefore = invalidRollTimeline.Snapshot();
    assert(!invalidRollTimeline.RollEdit(*invalidRollLeft, *invalidRollRight, TicksPerSecond));
    const auto invalidRollAfter = invalidRollTimeline.Snapshot();
    assert(invalidRollAfter.clips[0].sourceOut == invalidRollBefore.clips[0].sourceOut);
    assert(invalidRollAfter.clips[1].timelineStart == invalidRollBefore.clips[1].timelineStart);

    // Multi-selection group move is atomic, preserves relative offsets, and is undoable.
    TimelineEngine groupTimeline;
    assert(groupTimeline.SetDuration(30 * TicksPerSecond));
    const auto groupVideo = groupTimeline.AddTrack(TrackType::Video, "Group V1");
    const auto groupOverlay = groupTimeline.AddTrack(TrackType::Overlay, "Group V2");
    assert(groupVideo && groupOverlay);
    const auto groupA = groupTimeline.AddClip(*groupVideo, "group-a", 0, 4 * TicksPerSecond, 2 * TicksPerSecond);
    const auto groupB = groupTimeline.AddClip(*groupOverlay, "group-b", 0, 3 * TicksPerSecond, 7 * TicksPerSecond);
    assert(groupA && groupB);
    assert(groupTimeline.MoveClips({*groupA, *groupB}, 2 * TicksPerSecond, 0));
    auto groupState = groupTimeline.Snapshot();
    const auto groupAAfter = std::find_if(groupState.clips.begin(), groupState.clips.end(),
        [&](const Clip& clip) { return clip.id == *groupA; });
    const auto groupBAfter = std::find_if(groupState.clips.begin(), groupState.clips.end(),
        [&](const Clip& clip) { return clip.id == *groupB; });
    assert(groupAAfter != groupState.clips.end() && groupAAfter->timelineStart == 4 * TicksPerSecond);
    assert(groupBAfter != groupState.clips.end() && groupBAfter->timelineStart == 9 * TicksPerSecond);
    assert(groupTimeline.Undo());
    assert(!groupTimeline.MoveClips({*groupA, *groupB}, -3 * TicksPerSecond, 0));
    assert(groupTimeline.Snapshot().clips.size() == 2);

    // Magnetic snapping aligns a moving clip edge to another clip edge within tolerance.
    TimelineEngine snapTimeline;
    assert(snapTimeline.SetDuration(30 * TicksPerSecond));
    const auto snapTrack = snapTimeline.AddTrack(TrackType::Video, "Snap");
    assert(snapTrack);
    const auto snapMoving = snapTimeline.AddClip(*snapTrack, "moving", 0, 2 * TicksPerSecond,
        2 * TicksPerSecond);
    const auto snapTarget = snapTimeline.AddClip(*snapTrack, "target", 0, 2 * TicksPerSecond,
        8 * TicksPerSecond);
    assert(snapMoving && snapTarget);
    const auto snappedDelta = snapTimeline.SnapMoveDelta({*snapMoving}, 5 * TicksPerSecond + 8000000,
        2500000);
    assert(snappedDelta && *snappedDelta == 6 * TicksPerSecond);
    const auto unsnappedDelta = snapTimeline.SnapMoveDelta({*snapMoving}, 34000000, 2500000);
    assert(unsnappedDelta && *unsnappedDelta == 34000000);
    assert(!snapTimeline.SnapMoveDelta({*snapMoving, *snapMoving}, 0, 2500000));

    // Clipboard paste preserves complete clip data, relative offsets, and undoability.
    TimelineEngine clipboardTimeline;
    assert(clipboardTimeline.SetDuration(40 * TicksPerSecond));
    const auto clipboardVideo = clipboardTimeline.AddTrack(TrackType::Video, "Clipboard V");
    const auto clipboardAudio = clipboardTimeline.AddTrack(TrackType::Audio, "Clipboard A");
    assert(clipboardVideo && clipboardAudio);
    const auto clipboardA = clipboardTimeline.AddClip(*clipboardVideo, "clip-video", 0,
        3 * TicksPerSecond, 2 * TicksPerSecond);
    const auto clipboardB = clipboardTimeline.AddClip(*clipboardAudio, "clip-audio", 0,
        2 * TicksPerSecond, 6 * TicksPerSecond);
    assert(clipboardA && clipboardB);
    const auto clipboardState = clipboardTimeline.Snapshot();
    std::vector<Clip> copiedClips;
    for (const auto& clip : clipboardState.clips)
        if (clip.id == *clipboardA || clip.id == *clipboardB) copiedClips.push_back(clip);
    const auto pastedIds = clipboardTimeline.PasteClips(copiedClips, 2 * TicksPerSecond,
        12 * TicksPerSecond);
    assert(pastedIds && pastedIds->size() == 2);
    const auto pastedState = clipboardTimeline.Snapshot();
    const auto pastedA = std::find_if(pastedState.clips.begin(), pastedState.clips.end(),
        [&](const Clip& clip) { return clip.id == (*pastedIds)[0]; });
    const auto pastedB = std::find_if(pastedState.clips.begin(), pastedState.clips.end(),
        [&](const Clip& clip) { return clip.id == (*pastedIds)[1]; });
    assert(pastedA != pastedState.clips.end() && pastedA->timelineStart == 12 * TicksPerSecond);
    assert(pastedB != pastedState.clips.end() && pastedB->timelineStart == 16 * TicksPerSecond);
    assert(pastedA->assetId == "clip-video" && pastedB->assetId == "clip-audio");
    assert(clipboardTimeline.Undo());
    assert(clipboardTimeline.Snapshot().clips.size() == 2);
    assert(!clipboardTimeline.PasteClips(copiedClips, 2 * TicksPerSecond, 39 * TicksPerSecond));

    // Point markers and duration regions are real editable model data.
    TimelineEngine markerTimeline;
    assert(markerTimeline.SetDuration(20 * TicksPerSecond));
    const auto pointMarker = markerTimeline.AddMarker(3 * TicksPerSecond, "Scene change");
    const auto regionMarker = markerTimeline.AddMarker(5 * TicksPerSecond, "Dialogue", 4 * TicksPerSecond);
    assert(pointMarker && regionMarker);
    auto markerState = markerTimeline.Snapshot();
    assert(markerState.markers.size() == 2);
    assert(markerState.markers[0].duration == 0);
    assert(markerState.markers[1].duration == 4 * TicksPerSecond);
    assert(markerTimeline.UpdateMarker(*regionMarker, 6 * TicksPerSecond, "Interview", 3 * TicksPerSecond));
    assert(markerTimeline.Undo());
    markerState = markerTimeline.Snapshot();
    const auto restoredRegion = std::find_if(markerState.markers.begin(), markerState.markers.end(),
        [&](const TimelineMarker& marker) { return marker.id == *regionMarker; });
    assert(restoredRegion != markerState.markers.end() && restoredRegion->name == "Dialogue" &&
        restoredRegion->position == 5 * TicksPerSecond && restoredRegion->duration == 4 * TicksPerSecond);
    assert(markerTimeline.Redo());
    markerState = markerTimeline.Snapshot();
    const auto movedRegion = std::find_if(markerState.markers.begin(), markerState.markers.end(),
        [&](const TimelineMarker& marker) { return marker.id == *regionMarker; });
    assert(movedRegion != markerState.markers.end() && movedRegion->name == "Interview" &&
        movedRegion->position == 6 * TicksPerSecond && movedRegion->duration == 3 * TicksPerSecond);
    assert(!markerTimeline.UpdateMarker(*regionMarker, -TicksPerSecond, "Invalid", 0));
    assert(!markerTimeline.UpdateMarker(*regionMarker, 19 * TicksPerSecond, "Overflow", 2 * TicksPerSecond));
    assert(!markerTimeline.AddMarker(19 * TicksPerSecond, "Out of range", 2 * TicksPerSecond));
    assert(markerTimeline.RemoveMarker(*pointMarker));
    assert(markerTimeline.Undo());
    assert(markerTimeline.Snapshot().markers.size() == 2);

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
    const auto restoredAudioClip = std::find_if(restoredState.clips.begin(), restoredState.clips.end(),
        [&](const Clip& clip) { return clip.id == *audioClip; });
    assert(restoredAudioClip != restoredState.clips.end());
    assert(std::any_of(restoredAudioClip->automation.begin(), restoredAudioClip->automation.end(),
        [](const AutomationLane& lane) { return lane.property == ClipProperty::AudioFadeIn; }));
    assert(std::any_of(restoredAudioClip->automation.begin(), restoredAudioClip->automation.end(),
        [](const AutomationLane& lane) { return lane.property == ClipProperty::AudioFadeOut; }));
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

    // Asset drops use the same real AddClip transaction as other Timeline edits:
    // insertion must be undoable, redoable, and constrained by track lock and duration.
    TimelineEngine droppedAssetTimeline;
    assert(droppedAssetTimeline.SetDuration(20 * TicksPerSecond));
    const auto droppedVideoTrack = droppedAssetTimeline.AddTrack(TrackType::Video, "Drop V1");
    assert(droppedVideoTrack);
    const auto droppedClip = droppedAssetTimeline.AddClip(*droppedVideoTrack,
        "registered-video-guid", 0, 6 * TicksPerSecond, 3 * TicksPerSecond);
    assert(droppedClip);
    auto droppedState = droppedAssetTimeline.Snapshot();
    assert(droppedState.clips.size() == 1);
    assert(droppedState.clips.front().assetId == "registered-video-guid");
    assert(droppedState.clips.front().timelineStart == 3 * TicksPerSecond);
    assert(droppedAssetTimeline.Undo());
    assert(droppedAssetTimeline.Snapshot().clips.empty());
    assert(droppedAssetTimeline.Redo());
    droppedState = droppedAssetTimeline.Snapshot();
    assert(droppedState.clips.size() == 1 && droppedState.clips.front().id == *droppedClip);
    assert(droppedAssetTimeline.SetTrackState(*droppedVideoTrack, true, true, false, false, 1.0f, 0.0f, true));
    assert(!droppedAssetTimeline.AddClip(*droppedVideoTrack, "locked-drop", 0, TicksPerSecond, 8 * TicksPerSecond));
    assert(!droppedAssetTimeline.AddClip(*droppedVideoTrack, "", 0, TicksPerSecond, 0));
    assert(!droppedAssetTimeline.AddClip(*droppedVideoTrack, "invalid-duration", 4 * TicksPerSecond,
        4 * TicksPerSecond, 0));

    const auto markerPersistencePath = std::filesystem::temp_directory_path() / "gplatform-timeline-markers.gtimeline";
    assert(TimelineSerializer::Save(markerTimeline, markerPersistencePath));
    TimelineEngine restoredMarkers;
    assert(TimelineSerializer::Load(restoredMarkers, markerPersistencePath));
    const auto markerRoundTrip = restoredMarkers.Snapshot();
    assert(markerRoundTrip.markers.size() == 2);
    assert(markerRoundTrip.markers[0].id == markerState.markers[0].id);
    assert(markerRoundTrip.markers[1].name == "Dialogue");
    std::filesystem::remove(markerPersistencePath, removeError);
    return 0;
}
