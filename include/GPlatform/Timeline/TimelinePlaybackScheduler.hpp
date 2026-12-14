#pragma once

#include "GPlatform/Audio/TimelineAudioMixer.hpp"
#include "GPlatform/Audio/PitchPreservationEngine.hpp"
#include "GPlatform/Media/MediaFoundationDecoder.hpp"
#include "GPlatform/Timeline/PlaybackController.hpp"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <unordered_map>

namespace GPlatform::Timeline
{
    // Control-thread coordinator. Decoder workers own their SourceReaders;
    // this scheduler owns per-active-clip decoder lifetimes and bridges decoded
    // samples to the fixed-capacity audio mixer / video presenter.
    class TimelinePlaybackScheduler final
    {
    public:
        using AssetPathResolver = std::function<std::filesystem::path(const std::string& assetId)>;

        explicit TimelinePlaybackScheduler(AssetPathResolver resolver,
            std::uint32_t audioSampleRate = 48000, std::uint32_t audioChannels = 2);
        ~TimelinePlaybackScheduler();
        TimelinePlaybackScheduler(const TimelinePlaybackScheduler&) = delete;
        TimelinePlaybackScheduler& operator=(const TimelinePlaybackScheduler&) = delete;

        [[nodiscard]] bool Update(const PlaybackSnapshot& snapshot);
        // Forces every active decoder to seek to the next supplied snapshot, even
        // when the requested jump is smaller than the normal drift tolerance.
        void InvalidateForSeek() noexcept { m_forceSeek = true; }
        void SetPitchPreservationEnabled(bool enabled) noexcept { m_pitchPreservationEnabled = enabled; }
        [[nodiscard]] bool IsPitchPreservationEnabled() const noexcept { return m_pitchPreservationEnabled; }
        [[nodiscard]] bool TryGetVideoFrame(const ActiveClip& clip, Media::DecodedSample& frame);
        [[nodiscard]] std::size_t PumpAudio(Audio::TimelineAudioMixer& mixer,
            std::size_t maxBlocksPerClip = 4);
        void Shutdown() noexcept;
        [[nodiscard]] std::size_t ActiveDecoderCount() const noexcept;
        [[nodiscard]] std::size_t FailedDecoderCount() const noexcept;

    private:
        struct Entry;
        [[nodiscard]] static std::string Key(const ActiveClip& clip);
        [[nodiscard]] static float AutomationValue(const Clip& clip, ClipProperty property,
            Tick localPosition, float fallback) noexcept;
        [[nodiscard]] bool OpenEntry(const ActiveClip& clip, const std::string& key);
        void RemoveInactive(const std::vector<std::string>& activeKeys);
        Audio::TimelineAudioMixer* m_mixer = nullptr;

        AssetPathResolver m_resolver;
        std::uint32_t m_audioSampleRate = 48000;
        std::uint32_t m_audioChannels = 2;
        std::unordered_map<std::string, std::unique_ptr<Entry>> m_entries;
        std::size_t m_failedDecoders = 0;
        bool m_playing = false;
        bool m_forceSeek = false;
        bool m_pitchPreservationEnabled = true;
        double m_timelinePlaybackRate = 1.0;
    };
}
