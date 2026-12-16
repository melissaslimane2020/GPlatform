#pragma once

#include "GPlatform/Timeline/TimelineEngine.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <optional>
#include <vector>

namespace GPlatform::Timeline
{
    enum class PlaybackState : std::uint8_t { Stopped, Playing, Paused, Ended };

    struct PlaybackSnapshot
    {
        PlaybackState state = PlaybackState::Stopped;
        Tick position = 0;
        std::uint64_t frame = 0;
        double rate = 1.0;
        std::vector<ActiveClip> activeClips;
        std::vector<ActiveTransition> activeTransitions;
    };

    // A monotonic, deterministic master timeline clock. Decoder/audio/render
    // consumers sample the same position; no device clock is silently assumed.
    class PlaybackController final
    {
    public:
        using Clock = std::chrono::steady_clock;
        using TimePoint = Clock::time_point;

        explicit PlaybackController(TimelineEngine& timeline) : m_timeline(timeline)
        {
            m_position = m_timeline.Snapshot().playhead;
        }

        [[nodiscard]] bool Play()
        {
            std::lock_guard lock(m_mutex);
            if (m_scrubbing) return false;
            if (m_state == PlaybackState::Playing) return true;
            const auto state = m_timeline.Snapshot();
            const Tick end = EffectiveOutPoint(state);
            if (end <= EffectiveInPoint(state)) return false;
            if (m_state == PlaybackState::Ended ||
                m_position < EffectiveInPoint(state) || m_position >= end)
                m_position = EffectiveInPoint(state);
            m_lastUpdate = Clock::now();
            m_state = PlaybackState::Playing;
            (void)m_timeline.SetPlaybackPosition(m_position);
            return true;
        }

        void Pause()
        {
            std::lock_guard lock(m_mutex);
            if (m_state != PlaybackState::Playing) return;
            AdvanceLocked(Clock::now());
            if (m_state == PlaybackState::Playing) m_state = PlaybackState::Paused;
        }

        void Stop()
        {
            std::lock_guard lock(m_mutex);
            m_state = PlaybackState::Stopped;
            m_scrubbing = false;
            m_resumeAfterScrub = false;
            m_position = EffectiveInPoint(m_timeline.Snapshot());
            m_lastUpdate = Clock::now();
            (void)m_timeline.SetPlaybackPosition(m_position);
        }

        [[nodiscard]] bool Seek(Tick position)
        {
            std::lock_guard lock(m_mutex);
            return SeekLocked(position);
        }

        [[nodiscard]] bool SeekFrame(std::uint64_t frame)
        {
            const auto state = m_timeline.Snapshot();
            const auto position = state.frameRate.FrameToTicks(frame);
            return position && Seek(*position);
        }

        // Scrubbing freezes the master clock while allowing repeated precise seeks.
        // The previous play/pause state is restored only when EndScrub requests it.
        [[nodiscard]] bool BeginScrub()
        {
            std::lock_guard lock(m_mutex);
            if (m_scrubbing) return true;
            if (m_state == PlaybackState::Playing) AdvanceLocked(Clock::now());
            m_resumeAfterScrub = m_state == PlaybackState::Playing;
            m_state = PlaybackState::Paused;
            m_scrubbing = true;
            m_lastUpdate = Clock::now();
            return true;
        }

        [[nodiscard]] bool ScrubTo(Tick position, bool snapToFrame = false)
        {
            std::lock_guard lock(m_mutex);
            if (!m_scrubbing) return false;
            if (snapToFrame)
            {
                const auto state = m_timeline.Snapshot();
                const auto frame = state.frameRate.TicksToFrame(position);
                if (!frame) return false;
                const auto snapped = state.frameRate.FrameToTicks(*frame);
                if (!snapped) return false;
                position = *snapped;
            }
            return SeekLocked(position);
        }

        [[nodiscard]] bool ScrubToFrame(std::uint64_t frame)
        {
            const auto state = m_timeline.Snapshot();
            const auto position = state.frameRate.FrameToTicks(frame);
            return position && ScrubTo(*position, false);
        }

        [[nodiscard]] bool EndScrub(bool resumePlayback = true)
        {
            std::lock_guard lock(m_mutex);
            if (!m_scrubbing) return false;
            m_scrubbing = false;
            const auto state = m_timeline.Snapshot();
            const Tick out = EffectiveOutPoint(state);
            if (resumePlayback && m_resumeAfterScrub && m_position < out)
            {
                m_lastUpdate = Clock::now();
                m_state = PlaybackState::Playing;
            }
            else if (m_state != PlaybackState::Ended)
                m_state = PlaybackState::Paused;
            m_resumeAfterScrub = false;
            return true;
        }

        [[nodiscard]] bool SetRate(double rate)
        {
            if (!std::isfinite(rate) || rate < 0.05 || rate > 8.0) return false;
            std::lock_guard lock(m_mutex);
            if (m_state == PlaybackState::Playing) AdvanceLocked(Clock::now());
            m_rate = rate;
            return true;
        }

        void SetLooping(bool enabled) noexcept
        {
            std::lock_guard lock(m_mutex);
            m_looping = enabled;
        }

        // AdvanceTo is also the deterministic test seam; production callers use Update().
        [[nodiscard]] PlaybackSnapshot AdvanceTo(TimePoint now)
        {
            std::lock_guard lock(m_mutex);
            AdvanceLocked(now);
            return SnapshotLocked();
        }

        [[nodiscard]] PlaybackSnapshot Update() { return AdvanceTo(Clock::now()); }

        [[nodiscard]] PlaybackSnapshot Snapshot() const
        {
            std::lock_guard lock(m_mutex);
            return SnapshotLocked();
        }

    private:
        static Tick EffectiveInPoint(const TimelineState& state) noexcept
        {
            return state.outPoint > state.inPoint ? state.inPoint : 0;
        }

        static Tick EffectiveOutPoint(const TimelineState& state) noexcept
        {
            return state.outPoint > state.inPoint ? state.outPoint : state.duration;
        }

        [[nodiscard]] bool SeekLocked(Tick position)
        {
            const auto state = m_timeline.Snapshot();
            const Tick in = EffectiveInPoint(state), out = EffectiveOutPoint(state);
            if (position < in || position > out) return false;
            m_position = position;
            m_lastUpdate = Clock::now();
            if (position == out && m_state == PlaybackState::Playing) m_state = PlaybackState::Ended;
            else if (m_state == PlaybackState::Ended) m_state = PlaybackState::Paused;
            return m_timeline.SetPlaybackPosition(position);
        }

        void AdvanceLocked(TimePoint now)
        {
            if (m_state != PlaybackState::Playing) { m_lastUpdate = now; return; }
            if (now < m_lastUpdate) { m_lastUpdate = now; return; }
            const auto elapsed = std::chrono::duration<long double>(now - m_lastUpdate).count();
            m_lastUpdate = now;
            if (!std::isfinite(elapsed) || elapsed <= 0.0L) return;
            const long double delta = elapsed * static_cast<long double>(TicksPerSecond) * m_rate;
            if (!std::isfinite(delta) || delta <= 0.0L) return;
            const auto state = m_timeline.Snapshot();
            const Tick in = EffectiveInPoint(state), out = EffectiveOutPoint(state);
            if (out <= in) { m_state = PlaybackState::Ended; return; }
            const long double next = static_cast<long double>(m_position) + delta;
            if (next >= static_cast<long double>(out))
            {
                if (m_looping)
                {
                    const long double span = static_cast<long double>(out - in);
                    const long double wrapped = std::fmod(next - in, span);
                    m_position = in + static_cast<Tick>(wrapped);
                }
                else
                {
                    m_position = out;
                    m_state = PlaybackState::Ended;
                }
            }
            else m_position = static_cast<Tick>(next);
            (void)m_timeline.SetPlaybackPosition(m_position);
        }

        [[nodiscard]] PlaybackSnapshot SnapshotLocked() const
        {
            PlaybackSnapshot result;
            result.state = m_state;
            result.position = m_position;
            result.rate = m_rate;
            const auto timeline = m_timeline.Snapshot();
            const auto frame = timeline.frameRate.TicksToFrame(m_position);
            result.frame = frame.value_or(0);
            if (m_state == PlaybackState::Playing || m_state == PlaybackState::Paused)
                result.activeClips = m_timeline.Evaluate(m_position);
            if (m_state == PlaybackState::Playing || m_state == PlaybackState::Paused)
                result.activeTransitions = m_timeline.EvaluateTransitions(m_position);
            return result;
        }

        TimelineEngine& m_timeline;
        mutable std::mutex m_mutex;
        PlaybackState m_state = PlaybackState::Stopped;
        Tick m_position = 0;
        double m_rate = 1.0;
        bool m_looping = false;
        bool m_scrubbing = false;
        bool m_resumeAfterScrub = false;
        TimePoint m_lastUpdate = Clock::now();
    };
}
