#pragma once

#include "GPlatform/Project/AssetReference.hpp"

#include "GPlatform/Timeline/Keyframes.hpp"

#include "GPlatform/Core/Guid.hpp"
#include <GPlatform/Timeline/ColorGrading.hpp>

#include <algorithm>
#include <cstddef>
#include <functional>
#include <numeric>
#include <cmath>
#include <cstdint>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace GPlatform::Timeline
{
    // Timeline time uses Media Foundation's 100-nanosecond unit. Frame rates
    // remain rational (for example 30000/1001), never stored as rounded floats.
    struct FrameRate
    {
        std::uint32_t numerator = 30;
        std::uint32_t denominator = 1;

        [[nodiscard]] bool IsValid() const noexcept
        {
            return numerator != 0 && denominator != 0;
        }

        [[nodiscard]] static std::optional<FrameRate> Create(std::uint32_t numerator,
            std::uint32_t denominator) noexcept
        {
            if (numerator == 0 || denominator == 0) return std::nullopt;
            const auto divisor = std::gcd(numerator, denominator);
            return FrameRate{numerator / divisor, denominator / divisor};
        }

        [[nodiscard]] std::optional<Tick> FrameToTicks(std::uint64_t frame) const noexcept
        {
            if (!IsValid()) return std::nullopt;
            const long double value = static_cast<long double>(frame) *
                static_cast<long double>(TicksPerSecond) * denominator / numerator;
            if (!std::isfinite(value) || value > static_cast<long double>(std::numeric_limits<Tick>::max()))
                return std::nullopt;
            return static_cast<Tick>(std::llround(value));
        }

        [[nodiscard]] std::optional<std::uint64_t> TicksToFrame(Tick ticks) const noexcept
        {
            if (!IsValid() || ticks < 0) return std::nullopt;
            const long double value = static_cast<long double>(ticks) * numerator /
                (static_cast<long double>(TicksPerSecond) * denominator);
            if (!std::isfinite(value) || value > static_cast<long double>(std::numeric_limits<std::uint64_t>::max()))
                return std::nullopt;
            return static_cast<std::uint64_t>(std::llround(value));
        }
    };

    enum class TrackType : std::uint8_t { Video, Audio, Image, TextGraphics, Overlay, Effects, Adjustment };
    enum class TimelineTransitionType : std::uint8_t {
        CrossDissolve, FadeIn, FadeOut, DipToBlack, DipToWhite,
        WipeLeft, WipeRight, WipeUp, WipeDown, IrisIn, IrisOut,
        RadialWipe, PushLeft, PushRight, SlideLeft, SlideRight,
        ZoomIn, ZoomOut, BlurDissolve, LumaFade
    };
    struct ClipAssetReferenceUpdate
    {
        std::string clipId;
        std::string assetId;
        Project::AssetReference reference;
    };

    struct Clip
    {
        std::string id;
        std::string assetId;
        std::string trackId;
        Tick sourceIn = 0;
        Tick sourceOut = 0; // exclusive
        Tick timelineStart = 0;
        double playbackRate = 1.0;
        bool enabled = true;
        std::vector<AutomationLane> automation;
        ColorCorrectionParameters colorCorrection;
        ColorGradingParameters colorGrading;
        Project::AssetReference assetReference;

        [[nodiscard]] std::optional<Tick> Duration() const noexcept
        {
            if (sourceIn < 0 || sourceOut <= sourceIn || !std::isfinite(playbackRate) || playbackRate <= 0.0)
                return std::nullopt;
            const long double duration = static_cast<long double>(sourceOut - sourceIn) / playbackRate;
            if (!std::isfinite(duration) || duration > static_cast<long double>(std::numeric_limits<Tick>::max()))
                return std::nullopt;
            return static_cast<Tick>(std::llround(duration));
        }

        [[nodiscard]] std::optional<Tick> TimelineEnd() const noexcept
        {
            const auto duration = Duration();
            if (!duration || timelineStart < 0 ||
                *duration > std::numeric_limits<Tick>::max() - timelineStart) return std::nullopt;
            return timelineStart + *duration;
        }
    };

    struct Track
    {
        std::string id;
        std::string name;
        TrackType type = TrackType::Video;
        std::uint32_t order = 0; // larger order is composited above smaller order
        bool enabled = true;
        bool visible = true;
        bool locked = false;
        bool muted = false;
        bool solo = false;
        float volume = 1.0f;
        float pan = 0.0f;
    };

    struct TimelineTransition { std::string id; std::string outgoingClipId; std::string incomingClipId; Tick timelineStart = 0; Tick duration = 0; TimelineTransitionType type = TimelineTransitionType::CrossDissolve; };

    // duration == 0 denotes a point marker; positive duration denotes a region.
    struct TimelineMarker
    {
        std::string id;
        std::string name;
        Tick position = 0;
        Tick duration = 0;
    };

    struct TimelineState
    {
        std::string id;
        std::string name = "Timeline";
        FrameRate frameRate{};
        Tick duration = 0;
        Tick playhead = 0;
        Tick inPoint = 0;
        Tick outPoint = 0;
        std::vector<Track> tracks;
        std::vector<Clip> clips;
        std::vector<TimelineTransition> transitions;
        std::vector<TimelineMarker> markers;
    };

    struct ActiveClip
    {
        Clip clip;
        Track track;
        Tick clipLocalPosition = 0;
        Tick sourcePosition = 0;
    };

    struct ActiveTransition { TimelineTransition transition; ActiveClip outgoing; ActiveClip incoming; double progress = 0.0; };

    // Control-thread editing model. Every public mutation validates a complete
    // candidate state before publishing it; readers receive immutable snapshots.
    class TimelineEngine final
    {
    public:
        TimelineEngine()
        {
            m_state.id = Core::NewGuid();
        }

        [[nodiscard]] TimelineState Snapshot() const
        {
            std::lock_guard lock(m_mutex);
            return m_state;
        }

        [[nodiscard]] std::uint64_t Revision() const noexcept
        {
            std::lock_guard lock(m_mutex);
            return m_revision;
        }

        // Replace the complete serialized edit state atomically. Runtime history
        // is intentionally cleared so Undo cannot cross a project-load boundary.
        [[nodiscard]] bool ReplaceState(TimelineState state)
        {
            if (!Validate(state) || state.inPoint < 0 || state.outPoint < 0 ||
                (state.outPoint == 0 && state.inPoint != 0) ||
                (state.outPoint != 0 && state.outPoint <= state.inPoint) ||
                (state.duration > 0 && state.outPoint > state.duration))
                return false;
            std::lock_guard lock(m_mutex);
            m_state = std::move(state);
            m_undo.clear();
            m_redo.clear();
            ++m_revision;
            return true;
        }

        [[nodiscard]] bool SetName(std::string name)
        {
            if (name.empty() || name.size() > 256) return false;
            return Mutate([&](TimelineState& state) { state.name = std::move(name); return true; });
        }

        [[nodiscard]] bool SetFrameRate(FrameRate rate)
        {
            if (!rate.IsValid()) return false;
            return Mutate([&](TimelineState& state) { state.frameRate = rate; return true; });
        }

        [[nodiscard]] bool SetDuration(Tick duration)
        {
            if (duration < 0) return false;
            return Mutate([&](TimelineState& state)
            {
                state.duration = duration;
                if (state.playhead > duration) state.playhead = duration;
                if (state.outPoint > duration) state.outPoint = duration;
                return true;
            });
        }

        [[nodiscard]] bool SetPlayhead(Tick position)
        {
            return Mutate([&](TimelineState& state)
            {
                if (position < 0 || (state.duration > 0 && position > state.duration)) return false;
                state.playhead = position;
                return true;
            });
        }

        // Playback position is transient runtime state and must not create an
        // undo entry on every clock update.
        [[nodiscard]] bool SetPlaybackPosition(Tick position) noexcept
        {
            std::lock_guard lock(m_mutex);
            if (position < 0 || (m_state.duration > 0 && position > m_state.duration)) return false;
            m_state.playhead = position;
            return true;
        }

        [[nodiscard]] bool SetRange(Tick inPoint, Tick outPoint)
        {
            return Mutate([&](TimelineState& state)
            {
                if (inPoint < 0 || outPoint <= inPoint ||
                    (state.duration > 0 && outPoint > state.duration)) return false;
                state.inPoint = inPoint;
                state.outPoint = outPoint;
                return true;
            });
        }

        [[nodiscard]] std::optional<std::string> AddMarker(Tick position, std::string name, Tick duration = 0)
        {
            if (name.empty() || name.size() > 256 || position < 0 || duration < 0 ||
                duration > std::numeric_limits<Tick>::max() - position) return std::nullopt;
            std::optional<std::string> result;
            const bool changed = Mutate([&](TimelineState& state)
            {
                if (state.duration > 0 && position + duration > state.duration) return false;
                TimelineMarker marker{Core::NewGuid(), std::move(name), position, duration};
                result = marker.id;
                state.markers.push_back(std::move(marker));
                return true;
            });
            return changed ? result : std::nullopt;
        }

        [[nodiscard]] bool UpdateMarker(const std::string& markerId, Tick position,
            std::string name, Tick duration = 0)
        {
            if (name.empty() || name.size() > 256 || position < 0 || duration < 0 ||
                duration > std::numeric_limits<Tick>::max() - position) return false;
            return Mutate([&](TimelineState& state)
            {
                auto found = std::find_if(state.markers.begin(), state.markers.end(),
                    [&](const TimelineMarker& marker) { return marker.id == markerId; });
                if (found == state.markers.end() ||
                    (state.duration > 0 && position + duration > state.duration)) return false;
                found->position = position;
                found->duration = duration;
                found->name = std::move(name);
                return true;
            });
        }

        [[nodiscard]] bool RemoveMarker(const std::string& markerId)
        {
            return Mutate([&](TimelineState& state)
            {
                const auto found = std::find_if(state.markers.begin(), state.markers.end(),
                    [&](const TimelineMarker& marker) { return marker.id == markerId; });
                if (found == state.markers.end()) return false;
                state.markers.erase(found);
                return true;
            });
        }

        [[nodiscard]] std::optional<std::string> AddTrack(TrackType type, std::string name)
        {
            if (name.empty() || name.size() > 128) return std::nullopt;
            std::optional<std::string> result;
            const bool changed = Mutate([&](TimelineState& state)
            {
                Track track;
                track.id = Core::NewGuid();
                track.name = std::move(name);
                track.type = type;
                track.order = static_cast<std::uint32_t>(state.tracks.size());
                result = track.id;
                state.tracks.push_back(std::move(track));
                return true;
            });
            return changed ? result : std::nullopt;
        }

        [[nodiscard]] bool RemoveTrack(const std::string& trackId)
        {
            return Mutate([&](TimelineState& state)
            {
                const auto found = std::find_if(state.tracks.begin(), state.tracks.end(),
                    [&](const Track& track) { return track.id == trackId; });
                if (found == state.tracks.end() || found->locked) return false;
                state.tracks.erase(found);
                std::erase_if(state.clips, [&](const Clip& clip) { return clip.trackId == trackId; });
                std::erase_if(state.transitions, [&](const TimelineTransition& transition) {
                    return std::none_of(state.clips.begin(), state.clips.end(), [&](const Clip& clip) { return clip.id == transition.outgoingClipId; }) ||
                        std::none_of(state.clips.begin(), state.clips.end(), [&](const Clip& clip) { return clip.id == transition.incomingClipId; });
                });
                NormalizeTrackOrder(state);
                return true;
            });
        }

        [[nodiscard]] bool RenameTrack(const std::string& trackId, std::string name)
        {
            if (name.empty() || name.size() > 128) return false;
            return Mutate([&](TimelineState& state)
            {
                auto* track = FindTrack(state, trackId);
                if (!track || track->locked) return false;
                track->name = std::move(name);
                return true;
            });
        }

        [[nodiscard]] bool ReorderTrack(const std::string& trackId, std::uint32_t newOrder)
        {
            return Mutate([&](TimelineState& state)
            {
                auto found = std::find_if(state.tracks.begin(), state.tracks.end(),
                    [&](const Track& track) { return track.id == trackId; });
                if (found == state.tracks.end() || found->locked || newOrder >= state.tracks.size()) return false;
                const auto oldOrder = found->order;
                for (auto& track : state.tracks)
                {
                    if (track.id == trackId) continue;
                    if (oldOrder < newOrder && track.order > oldOrder && track.order <= newOrder) --track.order;
                    else if (newOrder < oldOrder && track.order >= newOrder && track.order < oldOrder) ++track.order;
                }
                found->order = newOrder;
                return true;
            });
        }

        [[nodiscard]] bool SetTrackState(const std::string& trackId, bool enabled, bool visible,
            bool muted, bool solo, float volume, float pan, bool locked)
        {
            if (!std::isfinite(volume) || volume < 0.0f || volume > 4.0f ||
                !std::isfinite(pan) || pan < -1.0f || pan > 1.0f) return false;
            return Mutate([&](TimelineState& state)
            {
                auto* track = FindTrack(state, trackId);
                if (!track) return false;
                if (track->locked)
                {
                    if (locked) return false;
                    track->locked = false;
                    return true;
                }
                track->enabled = enabled; track->visible = visible; track->muted = muted;
                track->solo = solo; track->volume = volume; track->pan = pan; track->locked = locked;
                return true;
            });
        }

        [[nodiscard]] std::optional<std::string> AddClip(const std::string& trackId,
            std::string assetId, Tick sourceIn, Tick sourceOut, Tick timelineStart, double playbackRate = 1.0)
        {
            if (assetId.empty() || assetId.size() > 1024) return std::nullopt;
            std::optional<std::string> result;
            const bool changed = Mutate([&](TimelineState& state)
            {
                auto* track = FindTrack(state, trackId);
                if (!track || track->locked || sourceIn < 0 || sourceOut <= sourceIn || timelineStart < 0 ||
                    !std::isfinite(playbackRate) || playbackRate <= 0.0) return false;
                Clip clip;
                clip.id = Core::NewGuid();
                clip.assetId = std::move(assetId);
                clip.trackId = trackId;
                clip.sourceIn = sourceIn;
                clip.sourceOut = sourceOut;
                clip.timelineStart = timelineStart;
                clip.playbackRate = playbackRate;
                if (!clip.TimelineEnd()) return false;
                if (state.duration > 0 && *clip.TimelineEnd() > state.duration) return false;
                result = clip.id;
                state.clips.push_back(std::move(clip));
                return true;
            });
            return changed ? result : std::nullopt;
        }

        [[nodiscard]] bool RemoveClip(const std::string& clipId)
        {
            return Mutate([&](TimelineState& state)
            {
                const auto found = std::find_if(state.clips.begin(), state.clips.end(),
                    [&](const Clip& clip) { return clip.id == clipId; });
                if (found == state.clips.end()) return false;
                const auto* track = FindTrack(state, found->trackId);
                if (!track || track->locked) return false;
                state.clips.erase(found);
                std::erase_if(state.transitions, [&](const TimelineTransition& transition) {
                    return transition.outgoingClipId == clipId || transition.incomingClipId == clipId;
                });
                return true;
            });
        }

        // Remove a clip and close its occupied timeline interval on its own
        // track. The complete edit is one undoable state transition.
        [[nodiscard]] bool RippleDeleteClip(const std::string& clipId)
        {
            return Mutate([&](TimelineState& state)
            {
                const auto found = std::find_if(state.clips.begin(), state.clips.end(),
                    [&](const Clip& clip) { return clip.id == clipId; });
                if (found == state.clips.end()) return false;
                const auto* track = FindTrack(state, found->trackId);
                const auto end = found->TimelineEnd();
                const auto duration = found->Duration();
                if (!track || track->locked || !end || !duration) return false;
                const std::string trackId = found->trackId;
                const Tick start = found->timelineStart;
                const Tick oldPlayhead = state.playhead;
                const std::string removedClipId = found->id;
                state.clips.erase(found);
                std::erase_if(state.transitions, [&](const TimelineTransition& transition) {
                    return transition.outgoingClipId == removedClipId || transition.incomingClipId == removedClipId;
                });
                for (auto& clip : state.clips)
                {
                    if (clip.trackId != trackId || clip.timelineStart < *end) continue;
                    if (clip.timelineStart < *duration) return false;
                    clip.timelineStart -= *duration;
                }
                if (oldPlayhead >= *end) state.playhead = oldPlayhead - *duration;
                else if (oldPlayhead > start) state.playhead = start;
                return true;
            });
        }

        [[nodiscard]] std::optional<std::string> InsertClipAt(const std::string& trackId,
            std::string assetId, Tick sourceIn, Tick sourceOut, Tick timelinePosition,
            double playbackRate = 1.0)
        {
            if (assetId.empty() || assetId.size() > 1024 || sourceIn < 0 ||
                sourceOut <= sourceIn || timelinePosition < 0 ||
                !std::isfinite(playbackRate) || playbackRate <= 0.0)
                return std::nullopt;
            std::optional<std::string> result;
            const bool changed = Mutate([&](TimelineState& state)
            {
                auto* track = FindTrack(state, trackId);
                if (!track || track->locked) return false;
                Clip inserted;
                inserted.id = Core::NewGuid();
                inserted.assetId = assetId;
                inserted.trackId = trackId;
                inserted.sourceIn = sourceIn;
                inserted.sourceOut = sourceOut;
                inserted.timelineStart = timelinePosition;
                inserted.playbackRate = playbackRate;
                const auto duration = inserted.Duration();
                if (!duration || *duration <= 0 ||
                    *duration > std::numeric_limits<Tick>::max() - timelinePosition)
                    return false;
                const Tick insertedEnd = timelinePosition + *duration;

                std::vector<Clip> rightSegments;
                for (auto& clip : state.clips)
                {
                    if (clip.trackId != trackId) continue;
                    const auto end = clip.TimelineEnd();
                    if (!end) return false;
                    if (clip.timelineStart >= timelinePosition)
                    {
                        if (clip.timelineStart > std::numeric_limits<Tick>::max() - *duration)
                            return false;
                        clip.timelineStart += *duration;
                    }
                    else if (*end > timelinePosition)
                    {
                        const Tick local = timelinePosition - clip.timelineStart;
                        const Tick sourceSplit = clip.sourceIn + static_cast<Tick>(
                            std::llround(static_cast<long double>(local) * clip.playbackRate));
                        if (sourceSplit <= clip.sourceIn || sourceSplit >= clip.sourceOut)
                            return false;
                        Clip right = clip;
                        right.id = Core::NewGuid();
                        right.sourceIn = sourceSplit;
                        right.timelineStart = insertedEnd;
                        clip.sourceOut = sourceSplit;
                        for (auto& lane : clip.automation)
                            std::erase_if(lane.keys, [&](const Keyframe& key) { return key.position > local; });
                        for (auto& lane : right.automation)
                        {
                            std::erase_if(lane.keys, [&](const Keyframe& key) { return key.position < local; });
                            for (auto& key : lane.keys) key.position -= local;
                            if (!lane.NormalizeAndValidate()) return false;
                        }
                        rightSegments.push_back(std::move(right));
                    }
                }
                for (auto& right : rightSegments) state.clips.push_back(std::move(right));
                state.clips.push_back(std::move(inserted));
                if (state.duration > 0)
                {
                    if (state.duration > std::numeric_limits<Tick>::max() - *duration) return false;
                    state.duration += *duration;
                }
                if (state.playhead >= timelinePosition)
                {
                    if (state.playhead > std::numeric_limits<Tick>::max() - *duration) return false;
                    state.playhead += *duration;
                }
                result = state.clips.back().id;
                return true;
            });
            return changed ? result : std::nullopt;
        }

        [[nodiscard]] std::optional<std::string> OverwriteClipAt(const std::string& trackId,
            std::string assetId, Tick sourceIn, Tick sourceOut, Tick timelinePosition,
            double playbackRate = 1.0)
        {
            if (assetId.empty() || assetId.size() > 1024 || sourceIn < 0 ||
                sourceOut <= sourceIn || timelinePosition < 0 ||
                !std::isfinite(playbackRate) || playbackRate <= 0.0)
                return std::nullopt;
            std::optional<std::string> result;
            const bool changed = Mutate([&](TimelineState& state)
            {
                auto* track = FindTrack(state, trackId);
                if (!track || track->locked) return false;
                Clip inserted;
                inserted.id = Core::NewGuid();
                inserted.assetId = assetId;
                inserted.trackId = trackId;
                inserted.sourceIn = sourceIn;
                inserted.sourceOut = sourceOut;
                inserted.timelineStart = timelinePosition;
                inserted.playbackRate = playbackRate;
                const auto duration = inserted.Duration();
                if (!duration || *duration <= 0 ||
                    *duration > std::numeric_limits<Tick>::max() - timelinePosition)
                    return false;
                const Tick overwriteEnd = timelinePosition + *duration;
                std::vector<Clip> rightSegments;
                bool valid = true;
                std::erase_if(state.clips, [&](Clip& clip)
                {
                    if (clip.trackId != trackId) return false;
                    const auto oldEnd = clip.TimelineEnd();
                    if (!oldEnd) { valid = false; return false; }
                    if (*oldEnd <= timelinePosition || clip.timelineStart >= overwriteEnd) return false;
                    const Tick oldStart = clip.timelineStart;
                    const Tick oldSourceIn = clip.sourceIn;
                    const double rate = clip.playbackRate;
                    const auto sourceAt = [&](Tick timeline)
                    {
                        return oldSourceIn + static_cast<Tick>(std::llround(
                            static_cast<long double>(timeline - oldStart) * rate));
                    };
                    if (oldStart < timelinePosition && *oldEnd > overwriteEnd)
                    {
                        const Tick leftSourceOut = sourceAt(timelinePosition);
                        const Tick rightSourceIn = sourceAt(overwriteEnd);
                        if (leftSourceOut <= oldSourceIn || rightSourceIn >= clip.sourceOut ||
                            rightSourceIn <= leftSourceOut) { valid = false; return false; }
                        Clip right = clip;
                        right.id = Core::NewGuid();
                        right.sourceIn = rightSourceIn;
                        right.timelineStart = overwriteEnd;
                        clip.sourceOut = leftSourceOut;
                        const Tick leftLocal = timelinePosition - oldStart;
                        const Tick rightLocal = overwriteEnd - oldStart;
                        for (auto& lane : clip.automation)
                            std::erase_if(lane.keys, [&](const Keyframe& key) { return key.position > leftLocal; });
                        for (auto& lane : right.automation)
                        {
                            std::erase_if(lane.keys, [&](const Keyframe& key) { return key.position < rightLocal; });
                            for (auto& key : lane.keys) key.position -= rightLocal;
                            if (!lane.NormalizeAndValidate()) { valid = false; return false; }
                        }
                        rightSegments.push_back(std::move(right));
                        return false;
                    }
                    if (oldStart < timelinePosition)
                    {
                        const Tick leftSourceOut = sourceAt(timelinePosition);
                        if (leftSourceOut <= oldSourceIn) { valid = false; return false; }
                        clip.sourceOut = leftSourceOut;
                        const Tick localEnd = timelinePosition - oldStart;
                        for (auto& lane : clip.automation)
                            std::erase_if(lane.keys, [&](const Keyframe& key) { return key.position > localEnd; });
                        return false;
                    }
                    if (*oldEnd > overwriteEnd)
                    {
                        const Tick rightSourceIn = sourceAt(overwriteEnd);
                        if (rightSourceIn >= clip.sourceOut) { valid = false; return false; }
                        const Tick localOffset = overwriteEnd - oldStart;
                        clip.sourceIn = rightSourceIn;
                        clip.timelineStart = overwriteEnd;
                        for (auto& lane : clip.automation)
                        {
                            std::erase_if(lane.keys, [&](const Keyframe& key) { return key.position < localOffset; });
                            for (auto& key : lane.keys) key.position -= localOffset;
                            if (!lane.NormalizeAndValidate()) { valid = false; return false; }
                        }
                        return false;
                    }
                    return true;
                });
                if (!valid) return false;
                for (auto& right : rightSegments) state.clips.push_back(std::move(right));
                state.clips.push_back(std::move(inserted));
                if (state.duration > 0) state.duration = (std::max)(state.duration, overwriteEnd);
                result = state.clips.back().id;
                return true;
            });
            return changed ? result : std::nullopt;
        }

        // Return a group move delta adjusted to the nearest timeline alignment target.
        // Targets are other clips' start/end edges plus playhead and active In/Out points.
        // A null result means the supplied selection is invalid; otherwise the original
        // delta is returned when no target lies within the requested snap tolerance.
        [[nodiscard]] std::optional<Tick> SnapMoveDelta(const std::vector<std::string>& clipIds,
            Tick proposedDelta, Tick tolerance) const
        {
            if (clipIds.empty() || tolerance < 0) return std::nullopt;
            std::lock_guard lock(m_mutex);
            std::unordered_set<std::string> selectedIds;
            std::vector<const Clip*> moving;
            moving.reserve(clipIds.size());
            for (const auto& id : clipIds)
            {
                if (id.empty() || !selectedIds.insert(id).second) return std::nullopt;
                const auto found = std::find_if(m_state.clips.begin(), m_state.clips.end(),
                    [&](const Clip& clip) { return clip.id == id; });
                if (found == m_state.clips.end() || !found->TimelineEnd()) return std::nullopt;
                moving.push_back(&*found);
            }

            std::vector<Tick> targets;
            targets.reserve(m_state.clips.size() * 2 + 3);
            for (const auto& clip : m_state.clips)
            {
                if (selectedIds.contains(clip.id)) continue;
                const auto end = clip.TimelineEnd();
                if (!end) continue;
                targets.push_back(clip.timelineStart);
                targets.push_back(*end);
            }
            targets.push_back(m_state.playhead);
            targets.push_back(m_state.inPoint);
            if (m_state.outPoint > m_state.inPoint) targets.push_back(m_state.outPoint);

            long double bestDistance = static_cast<long double>(tolerance) + 1.0L;
            long double bestDelta = static_cast<long double>(proposedDelta);
            for (const auto* clip : moving)
            {
                const auto end = clip->TimelineEnd();
                if (!end) return std::nullopt;
                const Tick edges[] = {clip->timelineStart, *end};
                for (const Tick edge : edges)
                {
                    const long double movedEdge = static_cast<long double>(edge) + proposedDelta;
                    if (movedEdge < 0.0L ||
                        movedEdge > static_cast<long double>(std::numeric_limits<Tick>::max())) continue;
                    for (const Tick target : targets)
                    {
                        const long double adjustment = static_cast<long double>(target) - movedEdge;
                        const long double distance = std::fabs(adjustment);
                        if (distance <= static_cast<long double>(tolerance) && distance < bestDistance)
                        {
                            const long double candidate = static_cast<long double>(proposedDelta) + adjustment;
                            if (candidate < static_cast<long double>(std::numeric_limits<Tick>::min()) ||
                                candidate > static_cast<long double>(std::numeric_limits<Tick>::max())) continue;
                            bestDistance = distance;
                            bestDelta = candidate;
                        }
                    }
                }
            }
            return static_cast<Tick>(std::llround(bestDelta));
        }

        // Paste a previously copied clip group at a new timeline origin. All clip
        // properties (automation and grading included) are preserved; identifiers are
        // regenerated and every destination track/range is validated atomically.
        [[nodiscard]] std::optional<std::vector<std::string>> PasteClips(
            const std::vector<Clip>& copiedClips, Tick sourceOrigin, Tick pasteAt)
        {
            if (copiedClips.empty() || sourceOrigin < 0 || pasteAt < 0) return std::nullopt;
            std::vector<std::string> createdIds;
            const bool changed = Mutate([&](TimelineState& state)
            {
                createdIds.clear();
                createdIds.reserve(copiedClips.size());
                for (const auto& source : copiedClips)
                {
                    const auto* target = FindTrack(state, source.trackId);
                    const auto duration = source.Duration();
                    if (!target || target->locked || !duration || source.timelineStart < sourceOrigin)
                        return false;
                    const long double relative = static_cast<long double>(source.timelineStart) - sourceOrigin;
                    const long double newStartValue = static_cast<long double>(pasteAt) + relative;
                    if (newStartValue < 0.0L ||
                        newStartValue > static_cast<long double>(std::numeric_limits<Tick>::max()))
                        return false;
                    Clip clone = source;
                    clone.id = Core::NewGuid();
                    clone.timelineStart = static_cast<Tick>(newStartValue);
                    const auto end = clone.TimelineEnd();
                    if (!end || (state.duration > 0 && *end > state.duration)) return false;
                    createdIds.push_back(clone.id);
                    state.clips.push_back(std::move(clone));
                }
                return !createdIds.empty();
            });
            return changed ? std::optional<std::vector<std::string>>(std::move(createdIds)) : std::nullopt;
        }

        [[nodiscard]] bool MoveClip(const std::string& clipId, const std::string& targetTrackId, Tick newStart)
        {
            return Mutate([&](TimelineState& state)
            {
                auto found = std::find_if(state.clips.begin(), state.clips.end(),
                    [&](const Clip& clip) { return clip.id == clipId; });
                auto* target = FindTrack(state, targetTrackId);
                if (found == state.clips.end() || !target || target->locked || newStart < 0) return false;
                const auto* source = FindTrack(state, found->trackId);
                if (!source || source->locked) return false;
                found->trackId = targetTrackId;
                found->timelineStart = newStart;
                const auto end = found->TimelineEnd();
                return end && (state.duration == 0 || *end <= state.duration);
            });
        }

        // Move a selected group as one atomic edit. Timeline and track-order offsets
        // are applied uniformly, preserving every clip's internal relationship.
        [[nodiscard]] bool MoveClips(const std::vector<std::string>& clipIds,
            Tick timelineDelta, std::int32_t trackOrderDelta)
        {
            if (clipIds.empty() || (timelineDelta == 0 && trackOrderDelta == 0)) return false;
            return Mutate([&](TimelineState& state)
            {
                std::unordered_set<std::string> uniqueIds;
                std::vector<Clip*> selected;
                selected.reserve(clipIds.size());
                for (const auto& id : clipIds)
                {
                    if (id.empty() || !uniqueIds.insert(id).second) return false;
                    auto found = std::find_if(state.clips.begin(), state.clips.end(),
                        [&](const Clip& clip) { return clip.id == id; });
                    if (found == state.clips.end()) return false;
                    const auto* source = FindTrack(state, found->trackId);
                    if (!source || source->locked) return false;
                    selected.push_back(&*found);
                }

                for (auto* clip : selected)
                {
                    const auto* source = FindTrack(state, clip->trackId);
                    const long double newStartValue = static_cast<long double>(clip->timelineStart) + timelineDelta;
                    const std::int64_t newOrder = static_cast<std::int64_t>(source->order) + trackOrderDelta;
                    if (newStartValue < 0.0L ||
                        newStartValue > static_cast<long double>(std::numeric_limits<Tick>::max()) ||
                        newOrder < 0 || newOrder >= static_cast<std::int64_t>(state.tracks.size()))
                        return false;
                    const auto target = std::find_if(state.tracks.begin(), state.tracks.end(),
                        [&](const Track& track) { return track.order == static_cast<std::uint32_t>(newOrder); });
                    if (target == state.tracks.end() || target->locked) return false;
                    clip->timelineStart = static_cast<Tick>(newStartValue);
                    clip->trackId = target->id;
                    const auto end = clip->TimelineEnd();
                    if (!end || (state.duration > 0 && *end > state.duration)) return false;
                }
                return true;
            });
        }

        [[nodiscard]] bool TrimClip(const std::string& clipId, Tick newSourceIn, Tick newSourceOut,
            Tick newTimelineStart)
        {
            return Mutate([&](TimelineState& state)
            {
                auto found = std::find_if(state.clips.begin(), state.clips.end(),
                    [&](const Clip& clip) { return clip.id == clipId; });
                if (found == state.clips.end() || newSourceIn < 0 || newSourceOut <= newSourceIn ||
                    newTimelineStart < 0) return false;
                const auto* track = FindTrack(state, found->trackId);
                if (!track || track->locked) return false;
                const Tick oldSourceIn = found->sourceIn;
                const Tick oldSourceOut = found->sourceOut;
                const Tick newSourceDuration = newSourceOut - newSourceIn;
                if (newSourceIn < oldSourceIn || newSourceOut > oldSourceOut) return false;
                const auto newTimelineDurationValue = static_cast<long double>(newSourceDuration) /
                    found->playbackRate;
                const long double leadingOffsetValue = static_cast<long double>(newSourceIn - oldSourceIn) /
                    found->playbackRate;
                if (!std::isfinite(newTimelineDurationValue) || !std::isfinite(leadingOffsetValue) ||
                    newTimelineDurationValue <= 0.0L ||
                    newTimelineDurationValue > static_cast<long double>(std::numeric_limits<Tick>::max()) ||
                    leadingOffsetValue > static_cast<long double>(std::numeric_limits<Tick>::max()))
                    return false;
                const Tick newTimelineDuration = static_cast<Tick>(std::llround(newTimelineDurationValue));
                const Tick leadingOffset = static_cast<Tick>(std::llround(leadingOffsetValue));
                if (leadingOffset > std::numeric_limits<Tick>::max() - newTimelineDuration) return false;
                const Tick retainedEnd = leadingOffset + newTimelineDuration;
                for (auto& lane : found->automation)
                {
                    std::erase_if(lane.keys, [&](const Keyframe& key)
                        { return key.position < leadingOffset || key.position > retainedEnd; });
                    for (auto& key : lane.keys) key.position -= leadingOffset;
                    if (!lane.NormalizeAndValidate()) return false;
                }
                found->sourceIn = newSourceIn;
                found->sourceOut = newSourceOut;
                found->timelineStart = newTimelineStart;
                const auto end = found->TimelineEnd();
                return end && (state.duration == 0 || *end <= state.duration) && newSourceDuration > 0;
            });
        }

        // Slip an edit without changing its timeline placement or duration.
        // The caller must ensure the source asset contains the shifted range.
        [[nodiscard]] bool SlipClip(const std::string& clipId, Tick sourceDelta)
        {
            if (sourceDelta == 0) return false;
            return Mutate([&](TimelineState& state)
            {
                auto found = std::find_if(state.clips.begin(), state.clips.end(),
                    [&](const Clip& clip) { return clip.id == clipId; });
                if (found == state.clips.end()) return false;
                const auto* track = FindTrack(state, found->trackId);
                if (!track || track->locked) return false;
                const long double shiftedIn = static_cast<long double>(found->sourceIn) + sourceDelta;
                const long double shiftedOut = static_cast<long double>(found->sourceOut) + sourceDelta;
                if (shiftedIn < 0.0L || shiftedOut <= shiftedIn ||
                    shiftedOut > static_cast<long double>(std::numeric_limits<Tick>::max())) return false;
                found->sourceIn = static_cast<Tick>(shiftedIn);
                found->sourceOut = static_cast<Tick>(shiftedOut);
                return found->TimelineEnd().has_value();
            });
        }

        // Roll the shared edit between two contiguous clips on one track.
        // Both clips must have the same playback rate so the shared timeline
        // boundary maps to the same source-time delta on both sides.
        [[nodiscard]] bool RollEdit(const std::string& leftClipId, const std::string& rightClipId,
            Tick boundaryDelta)
        {
            if (boundaryDelta == 0) return false;
            return Mutate([&](TimelineState& state)
            {
                auto left = std::find_if(state.clips.begin(), state.clips.end(),
                    [&](const Clip& clip) { return clip.id == leftClipId; });
                auto right = std::find_if(state.clips.begin(), state.clips.end(),
                    [&](const Clip& clip) { return clip.id == rightClipId; });
                if (left == state.clips.end() || right == state.clips.end() || left == right ||
                    left->trackId != right->trackId || left->playbackRate != right->playbackRate) return false;
                const auto* track = FindTrack(state, left->trackId);
                const auto leftEnd = left->TimelineEnd();
                const auto rightEnd = right->TimelineEnd();
                if (!track || track->locked || !leftEnd || !rightEnd || *leftEnd != right->timelineStart) return false;
                const long double sourceDeltaValue = static_cast<long double>(boundaryDelta) * left->playbackRate;
                if (!std::isfinite(sourceDeltaValue) ||
                    sourceDeltaValue > static_cast<long double>(std::numeric_limits<Tick>::max()) ||
                    sourceDeltaValue < static_cast<long double>(std::numeric_limits<Tick>::min())) return false;
                const Tick sourceDelta = static_cast<Tick>(std::llround(sourceDeltaValue));
                const long double newLeftOutValue = static_cast<long double>(left->sourceOut) + sourceDelta;
                const long double newRightInValue = static_cast<long double>(right->sourceIn) + sourceDelta;
                const long double newBoundaryValue = static_cast<long double>(right->timelineStart) + boundaryDelta;
                if (newLeftOutValue > static_cast<long double>(std::numeric_limits<Tick>::max()) ||
                    newRightInValue < 0.0L || newRightInValue >= static_cast<long double>(right->sourceOut) ||
                    newBoundaryValue <= static_cast<long double>(left->timelineStart) ||
                    newBoundaryValue >= static_cast<long double>(*rightEnd)) return false;
                const Tick newLeftOut = static_cast<Tick>(newLeftOutValue);
                const Tick newRightIn = static_cast<Tick>(newRightInValue);
                const Tick newBoundary = static_cast<Tick>(newBoundaryValue);
                left->sourceOut = newLeftOut;
                right->sourceIn = newRightIn;
                right->timelineStart = newBoundary;
                return left->TimelineEnd() == std::optional<Tick>(newBoundary) && right->TimelineEnd() == rightEnd;
            });
        }

        // Slide a middle clip between two contiguous neighbours. The outer
        // sequence boundaries remain fixed; all three clips must share a rate.
        [[nodiscard]] bool SlideClip(const std::string& clipId, Tick timelineDelta)
        {
            if (timelineDelta == 0) return false;
            return Mutate([&](TimelineState& state)
            {
                auto middle = std::find_if(state.clips.begin(), state.clips.end(),
                    [&](const Clip& clip) { return clip.id == clipId; });
                if (middle == state.clips.end()) return false;
                const auto* track = FindTrack(state, middle->trackId);
                const auto middleEnd = middle->TimelineEnd();
                if (!track || track->locked || !middleEnd) return false;
                auto previous = state.clips.end();
                auto next = state.clips.end();
                for (auto it = state.clips.begin(); it != state.clips.end(); ++it)
                {
                    if (it == middle || it->trackId != middle->trackId) continue;
                    const auto end = it->TimelineEnd();
                    if (!end) return false;
                    if (*end == middle->timelineStart) previous = it;
                    if (it->timelineStart == *middleEnd) next = it;
                }
                if (previous == state.clips.end() || next == state.clips.end() ||
                    previous->playbackRate != middle->playbackRate || next->playbackRate != middle->playbackRate) return false;
                const long double sourceDeltaValue = static_cast<long double>(timelineDelta) * middle->playbackRate;
                if (!std::isfinite(sourceDeltaValue) ||
                    sourceDeltaValue > static_cast<long double>(std::numeric_limits<Tick>::max()) ||
                    sourceDeltaValue < static_cast<long double>(std::numeric_limits<Tick>::min())) return false;
                const Tick sourceDelta = static_cast<Tick>(std::llround(sourceDeltaValue));
                const long double newPreviousOutValue = static_cast<long double>(previous->sourceOut) + sourceDelta;
                const long double newNextInValue = static_cast<long double>(next->sourceIn) + sourceDelta;
                const long double newMiddleStartValue = static_cast<long double>(middle->timelineStart) + timelineDelta;
                const long double newNextStartValue = static_cast<long double>(next->timelineStart) + timelineDelta;
                if (newPreviousOutValue > static_cast<long double>(std::numeric_limits<Tick>::max()) ||
                    newNextInValue < 0.0L || newNextInValue >= static_cast<long double>(next->sourceOut) ||
                    newMiddleStartValue <= static_cast<long double>(previous->timelineStart) ||
                    newMiddleStartValue < 0.0L || newNextStartValue < 0.0L ||
                    newNextStartValue > static_cast<long double>(std::numeric_limits<Tick>::max()) ||
                    (state.duration > 0 && newNextStartValue > static_cast<long double>(state.duration))) return false;
                const Tick newPreviousOut = static_cast<Tick>(newPreviousOutValue);
                const Tick newNextIn = static_cast<Tick>(newNextInValue);
                const Tick newMiddleStart = static_cast<Tick>(newMiddleStartValue);
                const Tick newNextStart = static_cast<Tick>(newNextStartValue);
                previous->sourceOut = newPreviousOut;
                middle->timelineStart = newMiddleStart;
                next->sourceIn = newNextIn;
                next->timelineStart = newNextStart;
                const auto previousEnd = previous->TimelineEnd();
                const auto movedMiddleEnd = middle->TimelineEnd();
                return previousEnd && *previousEnd == newMiddleStart && movedMiddleEnd && *movedMiddleEnd == newNextStart;
            });
        }

        [[nodiscard]] std::optional<std::string> SplitClip(const std::string& clipId, Tick splitAt)
        {
            std::optional<std::string> result;
            const bool changed = Mutate([&](TimelineState& state)
            {
                auto found = std::find_if(state.clips.begin(), state.clips.end(),
                    [&](const Clip& clip) { return clip.id == clipId; });
                if (found == state.clips.end()) return false;
                const auto* track = FindTrack(state, found->trackId);
                const auto end = found->TimelineEnd();
                if (!track || track->locked || !end || splitAt <= found->timelineStart || splitAt >= *end) return false;
                const Tick local = splitAt - found->timelineStart;
                const Tick sourceSplit = found->sourceIn + static_cast<Tick>(std::llround(local * found->playbackRate));
                if (sourceSplit <= found->sourceIn || sourceSplit >= found->sourceOut) return false;
                Clip right = *found;
                right.id = Core::NewGuid();
                right.sourceIn = sourceSplit;
                right.timelineStart = splitAt;
                found->sourceOut = sourceSplit;
                for (auto& lane : found->automation)
                    std::erase_if(lane.keys, [&](const Keyframe& key) { return key.position > local; });
                for (auto& lane : right.automation)
                {
                    std::erase_if(lane.keys, [&](const Keyframe& key) { return key.position < local; });
                    for (auto& key : lane.keys) key.position -= local;
                }
                result = right.id;
                state.clips.push_back(std::move(right));
                return true;
            });
            return changed ? result : std::nullopt;
        }

        // Trim exactly one edge of a clip and optionally close the resulting gap
        // on its track. Source and timeline values use the engine's 100-ns ticks.
        [[nodiscard]] bool RippleTrimClip(const std::string& clipId, Tick newSourceIn,
            Tick newSourceOut, bool rippleFollowing = true)
        {
            return Mutate([&](TimelineState& state)
            {
                auto found = std::find_if(state.clips.begin(), state.clips.end(),
                    [&](const Clip& clip) { return clip.id == clipId; });
                if (found == state.clips.end()) return false;
                const auto* track = FindTrack(state, found->trackId);
                const auto oldEnd = found->TimelineEnd();
                if (!track || track->locked || !oldEnd) return false;

                const Tick oldSourceIn = found->sourceIn;
                const Tick oldSourceOut = found->sourceOut;
                const Tick oldStart = found->timelineStart;
                const double rate = found->playbackRate;
                const bool trimLeading = newSourceIn > oldSourceIn && newSourceOut == oldSourceOut;
                const bool trimTrailing = newSourceIn == oldSourceIn && newSourceOut < oldSourceOut;
                if ((!trimLeading && !trimTrailing) || newSourceIn < oldSourceIn ||
                    newSourceOut > oldSourceOut || newSourceOut <= newSourceIn)
                    return false;

                const auto oldDurationValue = found->Duration();
                const long double newDurationExact =
                    static_cast<long double>(newSourceOut - newSourceIn) / rate;
                if (!oldDurationValue || !std::isfinite(newDurationExact) ||
                    newDurationExact <= 0.0L ||
                    newDurationExact > static_cast<long double>(std::numeric_limits<Tick>::max()))
                    return false;
                const Tick oldDuration = *oldDurationValue;
                const Tick newDuration = static_cast<Tick>(std::llround(newDurationExact));
                if (newDuration <= 0 || newDuration >= oldDuration) return false;
                const Tick removedTimelineTicks = oldDuration - newDuration;
                const Tick leadingOffset = trimLeading
                    ? static_cast<Tick>(std::llround(
                        static_cast<long double>(newSourceIn - oldSourceIn) / rate))
                    : 0;
                if (leadingOffset < 0 || leadingOffset > oldDuration) return false;

                const std::string trackId = found->trackId;
                found->sourceIn = newSourceIn;
                found->sourceOut = newSourceOut;

                for (auto& lane : found->automation)
                {
                    if (trimLeading)
                    {
                        std::erase_if(lane.keys, [&](const Keyframe& key)
                            { return key.position < leadingOffset; });
                        for (auto& key : lane.keys) key.position -= leadingOffset;
                    }
                    std::erase_if(lane.keys, [&](const Keyframe& key)
                        { return key.position > newDuration; });
                    if (!lane.NormalizeAndValidate()) return false;
                }

                if (rippleFollowing)
                {
                    for (auto& clip : state.clips)
                    {
                        if (clip.id == clipId || clip.trackId != trackId ||
                            clip.timelineStart < *oldEnd) continue;
                        if (clip.timelineStart < removedTimelineTicks) return false;
                        clip.timelineStart -= removedTimelineTicks;
                    }
                }

                const Tick newEnd = oldStart + newDuration;
                return newEnd >= oldStart &&
                    (state.duration == 0 || newEnd <= state.duration);
            });
        }

        [[nodiscard]] std::optional<std::string> AddTransition(const std::string& outgoingId, const std::string& incomingId, Tick start, Tick duration, TimelineTransitionType type)
        {
            if (outgoingId.empty() || incomingId.empty() || outgoingId == incomingId || start < 0 || duration <= 0 || static_cast<std::uint8_t>(type) > static_cast<std::uint8_t>(TimelineTransitionType::LumaFade) || duration > std::numeric_limits<Tick>::max() - start) return std::nullopt;
            std::optional<std::string> result;
            const bool changed = Mutate([&](TimelineState& state) {
                const auto out = std::find_if(state.clips.begin(), state.clips.end(), [&](const Clip& c) { return c.id == outgoingId; });
                const auto in = std::find_if(state.clips.begin(), state.clips.end(), [&](const Clip& c) { return c.id == incomingId; });
                if (out == state.clips.end() || in == state.clips.end()) return false;
                const auto* ot = FindTrack(state, out->trackId); const auto* it = FindTrack(state, in->trackId);
                const auto oe = out->TimelineEnd(); const auto ie = in->TimelineEnd(); const Tick end = start + duration;
                if (!ot || !it || ot->type != TrackType::Video || it->type != TrackType::Video || !oe || !ie || start < out->timelineStart || start < in->timelineStart || end > *oe || end > *ie || (state.duration > 0 && end > state.duration)) return false;
                for (const auto& existing : state.transitions)
                    if (start < existing.timelineStart + existing.duration &&
                        existing.timelineStart < end) return false;
                TimelineTransition t; t.id = Core::NewGuid(); t.outgoingClipId = outgoingId; t.incomingClipId = incomingId; t.timelineStart = start; t.duration = duration; t.type = type;
                result = t.id; state.transitions.push_back(std::move(t)); return true;
            });
            return changed ? result : std::nullopt;
        }

        [[nodiscard]] bool RemoveTransition(const std::string& id) {
            return Mutate([&](TimelineState& state) { const auto it = std::find_if(state.transitions.begin(), state.transitions.end(), [&](const TimelineTransition& t) { return t.id == id; }); if (it == state.transitions.end()) return false; state.transitions.erase(it); return true; });
        }

        [[nodiscard]] std::vector<ActiveTransition> EvaluateTransitions(Tick position) const {
            std::vector<ActiveTransition> result; const auto active = Evaluate(position); const auto state = Snapshot();
            for (const auto& t : state.transitions) {
                if (position < t.timelineStart || position >= t.timelineStart + t.duration) continue;
                const auto out = std::find_if(active.begin(), active.end(), [&](const ActiveClip& c) { return c.clip.id == t.outgoingClipId; });
                const auto in = std::find_if(active.begin(), active.end(), [&](const ActiveClip& c) { return c.clip.id == t.incomingClipId; });
                if (out == active.end() || in == active.end()) continue;
                const double p = static_cast<double>(position - t.timelineStart) / static_cast<double>(t.duration);
                result.push_back({t, *out, *in, (std::clamp)(p, 0.0, 1.0)});
            }
            return result;
        }
        // Attach the Registry-owned durable identity to an existing clip.
        // assetId remains the legacy/runtime GUID field and is kept synchronized.
        // Atomically update a batch of clip references as one undoable Timeline edit.
        [[nodiscard]] bool SetClipAssetReferences(
            const std::vector<ClipAssetReferenceUpdate>& references,
            std::optional<std::uint64_t> expectedRevision = std::nullopt)
        {
            if (references.empty()) return !expectedRevision || Revision() == *expectedRevision;
            std::unordered_set<std::string> ids;
            for (const auto& update : references)
            {
                const auto& reference = update.reference;
                if (update.clipId.empty() || update.assetId.empty() || update.assetId.size() > 1024 ||
                    !ids.insert(update.clipId).second ||
                    (!reference.assetGuid.empty() && reference.assetGuid != update.assetId) ||
                    static_cast<std::uint8_t>(reference.expectedType) >
                        static_cast<std::uint8_t>(Project::AssetType::Video) ||
                    (!reference.registryNamespace.projectId.value.empty() &&
                        !reference.registryNamespace.IsValid())) return false;
                if (reference.assetGuid.empty())
                {
                    if (reference.expectedType != Project::AssetType::Unknown ||
                        !reference.lastKnownRelativePath.empty() ||
                        !reference.contentSha256.empty() ||
                        !reference.registryNamespace.projectId.value.empty()) return false;
                }
                else
                {
                    if (reference.assetGuid.size() > 1024) return false;
                    if (!reference.contentSha256.empty())
                    {
                        if (reference.contentSha256.size() != 64) return false;
                        for (const unsigned char ch : reference.contentSha256)
                            if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return false;
                    }
                    const auto& path = reference.lastKnownRelativePath;
                    if (path.is_absolute() || path.has_root_name() || path.has_root_directory()) return false;
                    for (const auto& part : path)
                        if (part == L"." || part == L"..") return false;
                }
            }
            return Mutate([&](TimelineState& state)
            {
                if (expectedRevision && m_revision != *expectedRevision) return false;
                for (const auto& update : references)
                {
                    const auto found = std::find_if(state.clips.begin(), state.clips.end(),
                        [&](const Clip& clip) { return clip.id == update.clipId; });
                    if (found == state.clips.end()) return false;
                }
                for (const auto& update : references)
                {
                    const auto found = std::find_if(state.clips.begin(), state.clips.end(),
                        [&](const Clip& clip) { return clip.id == update.clipId; });
                    found->assetId = update.assetId;
                    found->assetReference = update.reference;
                }
                return true;
            });
        }

        [[nodiscard]] bool SetClipAssetReference(const std::string& clipId,
            Project::AssetReference reference)
        {
            if (reference.assetGuid.empty() || reference.assetGuid.size() > 1024 ||
                static_cast<std::uint8_t>(reference.expectedType) >
                    static_cast<std::uint8_t>(Project::AssetType::Video) ||
                (!reference.registryNamespace.projectId.value.empty() &&
                    !reference.registryNamespace.IsValid())) return false;
            if (!reference.contentSha256.empty())
            {
                if (reference.contentSha256.size() != 64) return false;
                for (const unsigned char ch : reference.contentSha256)
                    if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return false;
            }
            const auto& path = reference.lastKnownRelativePath;
            if (path.is_absolute() || path.has_root_name() || path.has_root_directory()) return false;
            for (const auto& part : path)
                if (part == L"." || part == L"..") return false;
            return Mutate([&](TimelineState& state)
            {
                const auto found = std::find_if(state.clips.begin(), state.clips.end(),
                    [&](const Clip& clip) { return clip.id == clipId; });
                if (found == state.clips.end()) return false;
                found->assetId = reference.assetGuid;
                found->assetReference = std::move(reference);
                return true;
            });
        }

        [[nodiscard]] bool SetAutomation(const std::string& clipId, AutomationLane lane)
        {
            if (!lane.NormalizeAndValidate()) return false;
            return Mutate([&](TimelineState& state)
            {
                auto found = std::find_if(state.clips.begin(), state.clips.end(),
                    [&](const Clip& clip) { return clip.id == clipId; });
                if (found == state.clips.end()) return false;
                const auto* track = FindTrack(state, found->trackId);
                const auto duration = found->Duration();
                if (!track || track->locked || !duration) return false;
                for (const auto& key : lane.keys) if (key.position > *duration) return false;
                const auto existing = std::find_if(found->automation.begin(), found->automation.end(),
                    [&](const AutomationLane& value) { return value.property == lane.property; });
                if (existing == found->automation.end()) found->automation.push_back(std::move(lane));
                else *existing = std::move(lane);
                return true;
            });
        }

        // Audio fades are stored as clip automation lanes, so they participate
        // in undo/redo and the existing project serialization path.
        [[nodiscard]] bool SetAudioFadeIn(const std::string& clipId, Tick fadeDuration,
            Interpolation interpolation = Interpolation::EaseInOut)
        {
            return SetAudioFade(clipId, ClipProperty::AudioFadeIn, fadeDuration, interpolation);
        }

        [[nodiscard]] bool SetAudioFadeOut(const std::string& clipId, Tick fadeDuration,
            Interpolation interpolation = Interpolation::EaseInOut)
        {
            return SetAudioFade(clipId, ClipProperty::AudioFadeOut, fadeDuration, interpolation);
        }

        [[nodiscard]] bool ClearAudioFades(const std::string& clipId)
        {
            return Mutate([&](TimelineState& state)
            {
                auto found = std::find_if(state.clips.begin(), state.clips.end(),
                    [&](const Clip& clip) { return clip.id == clipId; });
                if (found == state.clips.end()) return false;
                const auto* track = FindTrack(state, found->trackId);
                if (!track || track->locked || track->type != TrackType::Audio) return false;
                const auto before = found->automation.size();
                for (auto it = found->automation.begin(); it != found->automation.end();)
                {
                    if (it->property == ClipProperty::AudioFadeIn ||
                        it->property == ClipProperty::AudioFadeOut)
                        it = found->automation.erase(it);
                    else ++it;
                }
                return found->automation.size() != before;
            });
        }

        [[nodiscard]] bool SetColorCorrection(const std::string& clipId, ColorCorrectionParameters correction)
        {
            if (!ColorScience::Valid(correction)) return false;
            return Mutate([&](TimelineState& state)
            {
                auto found = std::find_if(state.clips.begin(), state.clips.end(),
                    [&](const Clip& clip) { return clip.id == clipId; });
                if (found == state.clips.end()) return false;
                const auto* track = FindTrack(state, found->trackId);
                if (!track || track->locked) return false;
                found->colorCorrection = std::move(correction);
                return true;
            });
        }

        [[nodiscard]] bool SetColorGrading(const std::string& clipId, ColorGradingParameters grading)
        {
            if (!ColorGradingDetail::Valid(grading)) return false;
            return Mutate([&](TimelineState& state)
            {
                auto found = std::find_if(state.clips.begin(), state.clips.end(),
                    [&](const Clip& clip) { return clip.id == clipId; });
                if (found == state.clips.end()) return false;
                const auto* track = FindTrack(state, found->trackId);
                if (!track || track->locked) return false;
                found->colorGrading = std::move(grading);
                return true;
            });
        }

        [[nodiscard]] std::vector<ActiveClip> Evaluate(Tick position) const
        {
            std::lock_guard lock(m_mutex);
            std::vector<ActiveClip> active;
            if (position < 0 || (m_state.duration > 0 && position > m_state.duration)) return active;
            const bool anySolo = std::any_of(m_state.tracks.begin(), m_state.tracks.end(),
                [](const Track& track) { return track.type == TrackType::Audio && track.enabled && track.solo; });
            for (const auto& clip : m_state.clips)
            {
                if (!clip.enabled || position < clip.timelineStart) continue;
                const auto end = clip.TimelineEnd();
                if (!end || position >= *end) continue;
                const auto* track = FindTrack(m_state, clip.trackId);
                if (!track || !track->enabled || (track->type != TrackType::Audio && !track->visible) ||
                    (track->type == TrackType::Audio && (track->muted || (anySolo && !track->solo)))) continue;
                const Tick local = position - clip.timelineStart;
                const Tick source = clip.sourceIn + static_cast<Tick>(std::llround(local * clip.playbackRate));
                active.push_back({clip, *track, local, std::min(source, clip.sourceOut - 1)});
            }
            std::stable_sort(active.begin(), active.end(), [](const ActiveClip& a, const ActiveClip& b)
            {
                if (a.track.order != b.track.order) return a.track.order < b.track.order;
                return a.clip.timelineStart < b.clip.timelineStart;
            });
            return active;
        }

        [[nodiscard]] bool Undo()
        {
            std::lock_guard lock(m_mutex);
            if (m_undo.empty()) return false;
            m_redo.push_back(m_state);
            m_state = std::move(m_undo.back());
            m_undo.pop_back();
            ++m_revision;
            return true;
        }

        [[nodiscard]] bool Redo()
        {
            std::lock_guard lock(m_mutex);
            if (m_redo.empty()) return false;
            m_undo.push_back(m_state);
            m_state = std::move(m_redo.back());
            m_redo.pop_back();
            ++m_revision;
            return true;
        }

        [[nodiscard]] bool CanUndo() const noexcept { std::lock_guard lock(m_mutex); return !m_undo.empty(); }
        [[nodiscard]] bool CanRedo() const noexcept { std::lock_guard lock(m_mutex); return !m_redo.empty(); }

    private:
        template<class Mutation>
        bool Mutate(Mutation&& mutation)
        {
            std::lock_guard lock(m_mutex);
            TimelineState candidate = m_state;
            if (!std::invoke(std::forward<Mutation>(mutation), candidate)) return false;
            if (!Validate(candidate)) return false;
            m_undo.push_back(std::move(m_state));
            if (m_undo.size() > 256) m_undo.erase(m_undo.begin());
            m_redo.clear();
            m_state = std::move(candidate);
            ++m_revision;
            return true;
        }

        static Track* FindTrack(TimelineState& state, const std::string& id) noexcept
        {
            const auto found = std::find_if(state.tracks.begin(), state.tracks.end(),
                [&](const Track& track) { return track.id == id; });
            return found == state.tracks.end() ? nullptr : &*found;
        }

        static const Track* FindTrack(const TimelineState& state, const std::string& id) noexcept
        {
            const auto found = std::find_if(state.tracks.begin(), state.tracks.end(),
                [&](const Track& track) { return track.id == id; });
            return found == state.tracks.end() ? nullptr : &*found;
        }

        static void NormalizeTrackOrder(TimelineState& state)
        {
            std::stable_sort(state.tracks.begin(), state.tracks.end(),
                [](const Track& a, const Track& b) { return a.order < b.order; });
            for (std::size_t i = 0; i < state.tracks.size(); ++i)
                state.tracks[i].order = static_cast<std::uint32_t>(i);
        }

        [[nodiscard]] bool SetAudioFade(const std::string& clipId, ClipProperty property,
            Tick fadeDuration, Interpolation interpolation)
        {
            if (fadeDuration < 0 ||
                (property != ClipProperty::AudioFadeIn && property != ClipProperty::AudioFadeOut) ||
                static_cast<std::uint8_t>(interpolation) >
                    static_cast<std::uint8_t>(Interpolation::EaseInOut)) return false;
            return Mutate([&](TimelineState& state)
            {
                auto found = std::find_if(state.clips.begin(), state.clips.end(),
                    [&](const Clip& clip) { return clip.id == clipId; });
                if (found == state.clips.end()) return false;
                const auto* track = FindTrack(state, found->trackId);
                const auto duration = found->Duration();
                if (!track || track->locked || track->type != TrackType::Audio || !duration ||
                    fadeDuration > *duration) return false;
                auto lane = std::find_if(found->automation.begin(), found->automation.end(),
                    [&](const AutomationLane& value) { return value.property == property; });
                if (fadeDuration == 0)
                {
                    if (lane == found->automation.end()) return true;
                    found->automation.erase(lane);
                    return true;
                }
                AutomationLane envelope;
                envelope.property = property;
                if (property == ClipProperty::AudioFadeIn)
                    envelope.keys = {{0, 0.0, interpolation}, {fadeDuration, 1.0, Interpolation::Linear}};
                else
                    envelope.keys = {{*duration - fadeDuration, 1.0, interpolation},
                        {*duration, 0.0, Interpolation::Linear}};
                if (lane == found->automation.end()) found->automation.push_back(std::move(envelope));
                else *lane = std::move(envelope);
                return true;
            });
        }

        static bool Validate(const TimelineState& state)
        {
            if (state.id.empty() || state.name.empty() || state.name.size() > 256 ||
                !state.frameRate.IsValid() || state.duration < 0 || state.playhead < 0 ||
                (state.duration > 0 && state.playhead > state.duration) ||
                state.inPoint < 0 || state.outPoint < 0 ||
                (state.outPoint == 0 && state.inPoint != 0) ||
                (state.outPoint != 0 && state.outPoint <= state.inPoint) ||
                (state.duration > 0 && state.outPoint > state.duration))
                return false;

            std::unordered_set<std::string> trackIds, clipIds;
            for (const auto& track : state.tracks)
            {
                if (track.id.empty() || !trackIds.insert(track.id).second ||
                    track.name.empty() || track.name.size() > 128 ||
                    static_cast<std::uint8_t>(track.type) > static_cast<std::uint8_t>(TrackType::Adjustment) ||
                    !std::isfinite(track.volume) || track.volume < 0.0f || track.volume > 4.0f ||
                    !std::isfinite(track.pan) || track.pan < -1.0f || track.pan > 1.0f)
                    return false;
            }
            for (const auto& clip : state.clips)
            {
                const auto end = clip.TimelineEnd();
                const auto duration = clip.Duration();
                if (clip.id.empty() || !clipIds.insert(clip.id).second ||
                    clip.assetId.empty() || clip.assetId.size() > 1024 ||
                    (!clip.assetReference.assetGuid.empty() &&
                        (clip.assetReference.assetGuid != clip.assetId ||
                         static_cast<std::uint8_t>(clip.assetReference.expectedType) >
                            static_cast<std::uint8_t>(Project::AssetType::Video) ||
                         (!clip.assetReference.registryNamespace.projectId.value.empty() &&
                            !clip.assetReference.registryNamespace.IsValid()))) ||
                    !trackIds.contains(clip.trackId) || !end || !duration ||
                    (state.duration > 0 && *end > state.duration) ||
                    clip.automation.size() > 8 ||
                    !ColorScience::Valid(clip.colorCorrection) ||
                    !ColorGradingDetail::Valid(clip.colorGrading))
                    return false;

                if (!clip.assetReference.assetGuid.empty())
                {
                    const auto& reference = clip.assetReference;
                    if ((!reference.contentSha256.empty() && reference.contentSha256.size() != 64) ||
                        reference.lastKnownRelativePath.is_absolute() ||
                        reference.lastKnownRelativePath.has_root_name() ||
                        reference.lastKnownRelativePath.has_root_directory()) return false;
                    for (const unsigned char ch : reference.contentSha256)
                        if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return false;
                    for (const auto& part : reference.lastKnownRelativePath)
                        if (part == L"." || part == L"..") return false;
                }
                else if (clip.assetReference.expectedType != Project::AssetType::Unknown ||
                    !clip.assetReference.lastKnownRelativePath.empty() ||
                    !clip.assetReference.contentSha256.empty() ||
                    !clip.assetReference.registryNamespace.projectId.value.empty()) return false;

                const auto* track = FindTrack(state, clip.trackId);
                if (!track) return false;
                std::unordered_set<std::uint8_t> properties;
                for (const auto& lane : clip.automation)
                {
                    const auto property = static_cast<std::uint8_t>(lane.property);
                    if (property > static_cast<std::uint8_t>(ClipProperty::AudioFadeOut) ||
                        !properties.insert(property).second)
                        return false;
                    Tick previousPosition = -1;
                    const bool fadeLane = lane.property == ClipProperty::AudioFadeIn ||
                        lane.property == ClipProperty::AudioFadeOut;
                    if (fadeLane && track->type != TrackType::Audio) return false;
                    for (const auto& key : lane.keys)
                    {
                        if (key.position < 0 || key.position > *duration ||
                            key.position <= previousPosition || !std::isfinite(key.value) ||
                            (fadeLane && (key.value < 0.0 || key.value > 1.0)) ||
                            static_cast<std::uint8_t>(key.interpolation) >
                                static_cast<std::uint8_t>(Interpolation::EaseInOut))
                            return false;
                        previousPosition = key.position;
                    }
                }
            }
            std::unordered_set<std::string> markerIds;
            for (const auto& marker : state.markers)
            {
                if (marker.id.empty() || !markerIds.insert(marker.id).second ||
                    marker.name.empty() || marker.name.size() > 256 || marker.position < 0 ||
                    marker.duration < 0 || marker.duration > std::numeric_limits<Tick>::max() - marker.position ||
                    (state.duration > 0 && marker.position + marker.duration > state.duration))
                    return false;
            }
            std::unordered_set<std::string> transitionIds;
            for (std::size_t transitionIndex = 0; transitionIndex < state.transitions.size(); ++transitionIndex)
            {
                const auto& transition = state.transitions[transitionIndex];
                for (std::size_t otherIndex = 0; otherIndex < transitionIndex; ++otherIndex)
                {
                    const auto& other = state.transitions[otherIndex];
                    if (static_cast<long double>(transition.timelineStart) <
                            static_cast<long double>(other.timelineStart) + other.duration &&
                        static_cast<long double>(other.timelineStart) <
                            static_cast<long double>(transition.timelineStart) + transition.duration)
                        return false;
                }
                if (transition.id.empty() || !transitionIds.insert(transition.id).second ||
                    transition.outgoingClipId == transition.incomingClipId ||
                    transition.timelineStart < 0 || transition.duration <= 0 || static_cast<std::uint8_t>(transition.type) > static_cast<std::uint8_t>(TimelineTransitionType::LumaFade) ||
                    transition.duration > std::numeric_limits<Tick>::max() - transition.timelineStart)
                    return false;
                const auto out = std::find_if(state.clips.begin(), state.clips.end(),
                    [&](const Clip& clip) { return clip.id == transition.outgoingClipId; });
                const auto in = std::find_if(state.clips.begin(), state.clips.end(),
                    [&](const Clip& clip) { return clip.id == transition.incomingClipId; });
                if (out == state.clips.end() || in == state.clips.end()) return false;
                const auto outEnd = out->TimelineEnd();
                const auto inEnd = in->TimelineEnd();
                const auto outTrack = std::find_if(state.tracks.begin(), state.tracks.end(),
                    [&](const Track& track) { return track.id == out->trackId; });
                const auto inTrack = std::find_if(state.tracks.begin(), state.tracks.end(),
                    [&](const Track& track) { return track.id == in->trackId; });
                const Tick end = transition.timelineStart + transition.duration;
                if (!outEnd || !inEnd || outTrack == state.tracks.end() || inTrack == state.tracks.end() ||
                    outTrack->type != TrackType::Video || inTrack->type != TrackType::Video ||
                    transition.timelineStart < out->timelineStart || transition.timelineStart < in->timelineStart ||
                    end > *outEnd || end > *inEnd || (state.duration > 0 && end > state.duration))
                    return false;
            }
            return true;
        }

        mutable std::mutex m_mutex;
        TimelineState m_state;
        std::uint64_t m_revision = 0;
        std::vector<TimelineState> m_undo;
        std::vector<TimelineState> m_redo;
    };
}
