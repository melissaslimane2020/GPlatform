#pragma once

#include "GPlatform/Audio/AudioEngine.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Audio {

enum class AudioQueueRepeatMode : std::uint8_t { Off, RepeatOne, RepeatAll };
enum class AudioQueueState : std::uint8_t { Empty, Stopped, Playing, Paused, Finished, Failed };

struct AudioQueueItem {
    std::uint64_t id = 0;
    std::filesystem::path path;
    AudioPlaybackOptions options{};
};

struct AudioQueueSnapshot {
    std::vector<AudioQueueItem> items;
    std::optional<std::uint64_t> currentItemId;
    AudioQueueState state = AudioQueueState::Empty;
    AudioQueueRepeatMode repeatMode = AudioQueueRepeatMode::Off;
};

// Control-thread playlist transport. Call Update() from the application's regular
// update loop to advance after a voice reaches Finished; no work is performed on
// the real-time audio callback.
class AudioPlaybackQueue final {
public:
    explicit AudioPlaybackQueue(AudioEngine& engine) noexcept : m_engine(engine) {}
    AudioPlaybackQueue(const AudioPlaybackQueue&) = delete;
    AudioPlaybackQueue& operator=(const AudioPlaybackQueue&) = delete;

    [[nodiscard]] std::uint64_t Add(const std::filesystem::path& path,
        const AudioPlaybackOptions& options = {}) {
        std::scoped_lock lock(m_mutex);
        if (path.empty() || m_nextId == 0) return 0;
        const auto id = m_nextId++;
        try { m_items.push_back(AudioQueueItem{id, path, options}); }
        catch (...) { --m_nextId; return 0; }
        if (m_state == AudioQueueState::Empty) m_state = AudioQueueState::Stopped;
        return id;
    }

    [[nodiscard]] std::uint64_t Insert(std::size_t index, const std::filesystem::path& path,
        const AudioPlaybackOptions& options = {}) {
        std::scoped_lock lock(m_mutex);
        if (path.empty() || index > m_items.size() || m_nextId == 0) return 0;
        const auto id = m_nextId++;
        try { m_items.insert(m_items.begin() + static_cast<std::ptrdiff_t>(index),
            AudioQueueItem{id, path, options}); }
        catch (...) { --m_nextId; return 0; }
        if (m_state == AudioQueueState::Empty) m_state = AudioQueueState::Stopped;
        if (m_currentId && index <= FindIndexLocked(*m_currentId)) ++m_currentIndex;
        return id;
    }

    [[nodiscard]] bool Remove(std::uint64_t itemId) noexcept {
        std::scoped_lock lock(m_mutex);
        const auto index = FindIndexLocked(itemId);
        if (index == npos) return false;
        const bool removingCurrent = m_currentId && *m_currentId == itemId;
        const bool wasActive = m_state == AudioQueueState::Playing || m_state == AudioQueueState::Paused;
        if (removingCurrent) (void)m_voice.Stop();
        m_items.erase(m_items.begin() + static_cast<std::ptrdiff_t>(index));
        if (m_items.empty()) {
            m_voice = {};
            m_currentId.reset();
            m_currentIndex = 0;
            m_state = AudioQueueState::Empty;
            return true;
        }
        if (removingCurrent) {
            m_currentId.reset();
            m_currentIndex = index < m_items.size() ? index : m_items.size() - 1;
            m_voice = {};
            m_state = AudioQueueState::Stopped;
            if (wasActive) return StartIndexLocked(m_currentIndex);
        } else if (m_currentId) {
            m_currentIndex = FindIndexLocked(*m_currentId);
        }
        return true;
    }

    [[nodiscard]] bool Move(std::size_t from, std::size_t to) noexcept {
        std::scoped_lock lock(m_mutex);
        if (from >= m_items.size() || to >= m_items.size()) return false;
        if (from == to) return true;
        AudioQueueItem item = std::move(m_items[from]);
        m_items.erase(m_items.begin() + static_cast<std::ptrdiff_t>(from));
        m_items.insert(m_items.begin() + static_cast<std::ptrdiff_t>(to), std::move(item));
        if (m_currentId) m_currentIndex = FindIndexLocked(*m_currentId);
        return true;
    }

    void Clear() noexcept {
        std::scoped_lock lock(m_mutex);
        (void)m_voice.Stop();
        m_voice = {};
        m_items.clear();
        m_currentId.reset();
        m_currentIndex = 0;
        m_state = AudioQueueState::Empty;
    }

    [[nodiscard]] bool Play() noexcept {
        std::scoped_lock lock(m_mutex);
        if (m_items.empty()) return false;
        if (m_state == AudioQueueState::Playing) return true;
        if (m_state == AudioQueueState::Paused) {
            if (m_voice.Play()) { m_state = AudioQueueState::Playing; return true; }
        }
        const auto index = m_currentId ? FindIndexLocked(*m_currentId) : 0;
        return StartIndexLocked(index == npos ? 0 : index);
    }

    [[nodiscard]] bool Pause() noexcept {
        std::scoped_lock lock(m_mutex);
        if (m_state != AudioQueueState::Playing || !m_voice.Pause()) return false;
        m_state = AudioQueueState::Paused;
        return true;
    }

    [[nodiscard]] bool Resume() noexcept { return Play(); }

    [[nodiscard]] bool Stop() noexcept {
        std::scoped_lock lock(m_mutex);
        if (m_state != AudioQueueState::Playing && m_state != AudioQueueState::Paused) return false;
        if (!m_voice.Stop()) return false;
        m_state = AudioQueueState::Stopped;
        return true;
    }

    [[nodiscard]] bool Next() noexcept {
        std::scoped_lock lock(m_mutex);
        if (m_items.empty()) return false;
        const auto current = m_currentId ? FindIndexLocked(*m_currentId) : npos;
        if (current == npos) return StartIndexLocked(0);
        if (current + 1 < m_items.size()) return StartIndexLocked(current + 1);
        if (m_repeatMode == AudioQueueRepeatMode::RepeatAll) return StartIndexLocked(0);
        return false;
    }

    [[nodiscard]] bool Previous() noexcept {
        std::scoped_lock lock(m_mutex);
        if (m_items.empty()) return false;
        const auto current = m_currentId ? FindIndexLocked(*m_currentId) : npos;
        if (current == npos) return StartIndexLocked(0);
        if (current > 0) return StartIndexLocked(current - 1);
        if (m_repeatMode == AudioQueueRepeatMode::RepeatAll) return StartIndexLocked(m_items.size() - 1);
        return false;
    }

    // Advances completed or failed voices. Invoke from the owning control/update thread.
    [[nodiscard]] bool Update() noexcept {
        std::scoped_lock lock(m_mutex);
        if (!m_currentId || (m_state != AudioQueueState::Playing && m_state != AudioQueueState::Paused))
            return false;
        if (m_state == AudioQueueState::Paused) return false;
        const auto playback = m_voice.GetPlaybackState();
        if (playback == AudioPlaybackState::Playing || playback == AudioPlaybackState::Scheduled)
            return false;
        if (playback == AudioPlaybackState::Stopped || playback == AudioPlaybackState::Invalidated) {
            m_state = AudioQueueState::Stopped;
            return false;
        }
        const auto current = FindIndexLocked(*m_currentId);
        if (current == npos) { m_state = AudioQueueState::Failed; return false; }
        if (playback == AudioPlaybackState::Finished && m_repeatMode == AudioQueueRepeatMode::RepeatOne)
            return StartIndexLocked(current);
        const auto next = current + 1;
        if (next < m_items.size()) return StartIndexLocked(next);
        if (m_repeatMode == AudioQueueRepeatMode::RepeatAll) return StartIndexLocked(0);
        m_state = playback == AudioPlaybackState::Failed ? AudioQueueState::Failed : AudioQueueState::Finished;
        return false;
    }

    void SetRepeatMode(AudioQueueRepeatMode mode) noexcept {
        std::scoped_lock lock(m_mutex);
        m_repeatMode = mode;
    }

    [[nodiscard]] AudioQueueSnapshot GetSnapshot() const {
        std::scoped_lock lock(m_mutex);
        return AudioQueueSnapshot{m_items, m_currentId, m_state, m_repeatMode};
    }

private:
    static constexpr std::size_t npos = static_cast<std::size_t>(-1);

    [[nodiscard]] std::size_t FindIndexLocked(std::uint64_t id) const noexcept {
        const auto it = std::find_if(m_items.begin(), m_items.end(),
            [id](const AudioQueueItem& item) { return item.id == id; });
        return it == m_items.end() ? npos : static_cast<std::size_t>(it - m_items.begin());
    }

    [[nodiscard]] bool StartIndexLocked(std::size_t index) noexcept {
        if (index >= m_items.size()) return false;
        // A queue is allowed to run on engines with a one-voice budget. Retire
        // the current voice before allocating the replacement, then report a
        // failed item explicitly instead of leaving a stale Playing state.
        if (m_voice.IsPlaying() || m_voice.IsPaused()) (void)m_voice.Stop();
        // Drop the last strong handle so AudioEngine can reclaim the stopped
        // native voice and free its configured voice-budget slot.
        m_voice = {};
        AudioVoice next;
        try { next = m_engine.PlayFile(m_items[index].path, m_items[index].options); }
        catch (...) {
            m_state = AudioQueueState::Failed;
            return false;
        }
        if (!next) {
            m_state = AudioQueueState::Failed;
            return false;
        }
        m_voice = std::move(next);
        m_currentIndex = index;
        m_currentId = m_items[index].id;
        const auto playback = m_voice.GetPlaybackState();
        m_state = playback == AudioPlaybackState::Paused ? AudioQueueState::Paused : AudioQueueState::Playing;
        return true;
    }

    AudioEngine& m_engine;
    mutable std::mutex m_mutex;
    std::vector<AudioQueueItem> m_items;
    AudioVoice m_voice;
    std::optional<std::uint64_t> m_currentId;
    std::size_t m_currentIndex = 0;
    std::uint64_t m_nextId = 1;
    AudioQueueRepeatMode m_repeatMode = AudioQueueRepeatMode::Off;
    AudioQueueState m_state = AudioQueueState::Empty;
};

} // namespace GPlatform::Audio
