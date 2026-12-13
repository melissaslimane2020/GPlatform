#include "GPlatform/Timeline/TimelinePlaybackScheduler.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

namespace GPlatform::Timeline
{
    struct TimelinePlaybackScheduler::Entry
    {
        ActiveClip activeClip;
        std::unique_ptr<Media::MediaFoundationDecoder> decoder;
        std::filesystem::path path;
        Media::DecoderStreamKind kind = Media::DecoderStreamKind::Video;
        int mixerSource = -1;
        Tick lastTimelinePosition = 0;
        Tick lastSourcePosition = 0;
        bool failed = false;
    };

    TimelinePlaybackScheduler::TimelinePlaybackScheduler(AssetPathResolver resolver,
        std::uint32_t audioSampleRate, std::uint32_t audioChannels)
        : m_resolver(std::move(resolver)), m_audioSampleRate(audioSampleRate),
          m_audioChannels(audioChannels)
    {
    }

    TimelinePlaybackScheduler::~TimelinePlaybackScheduler() { Shutdown(); }

    std::string TimelinePlaybackScheduler::Key(const ActiveClip& clip)
    {
        return clip.clip.id + (clip.track.type == TrackType::Audio ? ":audio" : ":video");
    }

    float TimelinePlaybackScheduler::AutomationValue(const Clip& clip, ClipProperty property,
        Tick localPosition, float fallback) noexcept
    {
        for (const auto& lane : clip.automation)
        {
            if (lane.property != property) continue;
            const auto value = lane.Evaluate(localPosition);
            if (value && std::isfinite(*value))
                return static_cast<float>(*value);
        }
        return fallback;
    }

    bool TimelinePlaybackScheduler::OpenEntry(const ActiveClip& clip, const std::string& key)
    {
        if (!m_resolver || (clip.track.type != TrackType::Audio && clip.track.type != TrackType::Video))
            return false;
        std::filesystem::path path;
        try { path = m_resolver(clip.clip.assetId); }
        catch (...) { return false; }
        if (path.empty()) return false;

        auto entry = std::make_unique<Entry>();
        entry->activeClip = clip;
        entry->path = path;
        entry->kind = clip.track.type == TrackType::Audio ?
            Media::DecoderStreamKind::Audio : Media::DecoderStreamKind::Video;
        entry->lastTimelinePosition = clip.clip.timelineStart + clip.clipLocalPosition;
        entry->lastSourcePosition = clip.sourcePosition;
        entry->decoder = std::make_unique<Media::MediaFoundationDecoder>();

        Media::DecoderConfig config;
        config.kind = entry->kind;
        config.queueCapacity = entry->kind == Media::DecoderStreamKind::Audio ? 16 : 6;
        config.audioOutputSampleRate = m_audioSampleRate;
        config.audioOutputChannels = m_audioChannels;
        if (!entry->decoder->Open(path, config) || !entry->decoder->Seek(clip.sourcePosition))
        {
            entry->failed = true;
            ++m_failedDecoders;
            entry->decoder->Close();
            m_entries.emplace(key, std::move(entry));
            return false;
        }
        m_entries.emplace(key, std::move(entry));
        return true;
    }

    bool TimelinePlaybackScheduler::Update(const PlaybackSnapshot& snapshot)
    {
        if (snapshot.state != PlaybackState::Playing && snapshot.state != PlaybackState::Paused)
        {
            Shutdown();
            return true;
        }

        std::vector<std::string> activeKeys;
        activeKeys.reserve(snapshot.activeClips.size());
        bool allReady = true;
        for (const auto& clip : snapshot.activeClips)
        {
            if (clip.track.type != TrackType::Audio && clip.track.type != TrackType::Video) continue;
            const auto key = Key(clip);
            activeKeys.push_back(key);
            auto found = m_entries.find(key);
            if (found == m_entries.end())
            {
                if (!OpenEntry(clip, key)) allReady = false;
                continue;
            }

            auto& entry = *found->second;
            if (entry.failed) { allReady = false; continue; }
            const Tick timelineNow = snapshot.position;
            const long double expected = static_cast<long double>(entry.lastSourcePosition) +
                static_cast<long double>(timelineNow - entry.lastTimelinePosition) * clip.clip.playbackRate;
            const long double difference = std::abs(expected - static_cast<long double>(clip.sourcePosition));
            constexpr Tick discontinuityTolerance = TicksPerSecond / 5;
            if (difference > static_cast<long double>(discontinuityTolerance) ||
                clip.sourcePosition < entry.lastSourcePosition)
            {
                if (!entry.decoder->Seek(clip.sourcePosition)) allReady = false;
            }
            entry.activeClip = clip;
            entry.lastTimelinePosition = timelineNow;
            entry.lastSourcePosition = clip.sourcePosition;
        }
        RemoveInactive(activeKeys);
        return allReady;
    }

    void TimelinePlaybackScheduler::RemoveInactive(const std::vector<std::string>& activeKeys)
    {
        for (auto it = m_entries.begin(); it != m_entries.end();)
        {
            if (std::find(activeKeys.begin(), activeKeys.end(), it->first) != activeKeys.end())
            {
                ++it;
                continue;
            }
            auto& entry = *it->second;
            if (entry.decoder) entry.decoder->Close();
            if (m_mixer && entry.mixerSource >= 0) m_mixer->ReleaseSource(entry.mixerSource);
            it = m_entries.erase(it);
        }
    }

    bool TimelinePlaybackScheduler::TryGetVideoFrame(const ActiveClip& clip, Media::DecodedSample& frame)
    {
        if (clip.track.type != TrackType::Video) return false;
        const auto found = m_entries.find(Key(clip));
        return found != m_entries.end() && !found->second->failed &&
            found->second->decoder->TryGetVideoFrameForClip(clip, frame);
    }

    std::size_t TimelinePlaybackScheduler::PumpAudio(Audio::TimelineAudioMixer& mixer,
        std::size_t maxBlocksPerClip)
    {
        m_mixer = &mixer;
        std::size_t submitted = 0;
        for (auto& pair : m_entries)
        {
            auto& entry = *pair.second;
            if (entry.failed || entry.kind != Media::DecoderStreamKind::Audio) continue;
            if (entry.mixerSource < 0)
            {
                entry.mixerSource = mixer.AcquireSource();
                if (entry.mixerSource < 0) { entry.failed = true; ++m_failedDecoders; continue; }
            }
            for (std::size_t blockIndex = 0; blockIndex < maxBlocksPerClip; ++blockIndex)
            {
                Media::DecodedSample block;
                if (!entry.decoder->TryPopAudioBlockForClip(entry.activeClip, block)) break;
                if (block.kind != Media::DecoderStreamKind::Audio || block.sampleRate != m_audioSampleRate ||
                    block.channels != m_audioChannels || block.bytesPerSample != sizeof(float) ||
                    block.data.empty() || block.data.size() % (m_audioChannels * sizeof(float)) != 0)
                {
                    entry.failed = true;
                    ++m_failedDecoders;
                    break;
                }
                const auto frames = static_cast<std::uint32_t>(
                    block.data.size() / (m_audioChannels * sizeof(float)));
                if (frames > Audio::TimelineAudioMixer::MaxFramesPerBlock) continue;
                const float volume = std::clamp(
                    AutomationValue(entry.activeClip.clip, ClipProperty::Volume,
                        entry.activeClip.clipLocalPosition, 1.0f) * entry.activeClip.track.volume,
                    0.0f, 8.0f);
                const float pan = std::clamp(
                    AutomationValue(entry.activeClip.clip, ClipProperty::Pan,
                        entry.activeClip.clipLocalPosition, entry.activeClip.track.pan) +
                        entry.activeClip.track.pan, -1.0f, 1.0f);
                if (mixer.Submit(entry.mixerSource, block.presentationTime,
                    reinterpret_cast<const float*>(block.data.data()), frames,
                    block.sampleRate, block.channels, volume, pan))
                    ++submitted;
            }
        }
        return submitted;
    }

    void TimelinePlaybackScheduler::Shutdown() noexcept
    {
        for (auto& pair : m_entries)
        {
            auto& entry = *pair.second;
            if (entry.decoder) entry.decoder->Close();
            // Source slots are retired by the mixer owner after the callback is detached.
        }
        if (m_mixer)
            for (auto& pair : m_entries)
                if (pair.second->mixerSource >= 0) m_mixer->ReleaseSource(pair.second->mixerSource);
        m_entries.clear();
        m_mixer = nullptr;
    }

    std::size_t TimelinePlaybackScheduler::ActiveDecoderCount() const noexcept
    {
        return static_cast<std::size_t>(std::count_if(m_entries.begin(), m_entries.end(),
            [](const auto& entry) { return entry.second && entry.second->decoder && !entry.second->failed; }));
    }

    std::size_t TimelinePlaybackScheduler::FailedDecoderCount() const noexcept { return m_failedDecoders; }
}
