#include "GPlatform/Timeline/TimelinePlaybackScheduler.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <deque>
#include <limits>
#include <utility>
#include <vector>

namespace GPlatform::Timeline
{
    struct TimelinePlaybackScheduler::Entry
    {
        struct PendingAudioBlock
        {
            Tick pts = 0;
            std::uint32_t frames = 0;
            float volume = 1.0f;
            float pan = 0.0f;
            std::array<float, Audio::TimelineAudioMixer::MaxFramesPerBlock *
                Audio::TimelineAudioMixer::OutputChannels> samples{};
        };
        ActiveClip activeClip;
        std::deque<PendingAudioBlock> pendingAudio;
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

    void TimelinePlaybackScheduler::SetPitchPreservationEnabled(bool enabled) noexcept
    {
        if (m_pitchPreservationEnabled == enabled) return;
        m_pitchPreservationEnabled = enabled;
        for (auto& pair : m_entries)
            if (pair.second) pair.second->pendingAudio.clear();
    }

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
        if (!m_resolver || (clip.track.type != TrackType::Audio && clip.track.type != TrackType::Video) ||
            (clip.track.type == TrackType::Audio && m_audioChannels != Audio::TimelineAudioMixer::OutputChannels))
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

        const bool rateChanged = std::abs(snapshot.rate - m_timelinePlaybackRate) > 1.0e-6;
        if (rateChanged)
        {
            for (auto& pair : m_entries)
                if (pair.second) pair.second->pendingAudio.clear();
            m_timelinePlaybackRate = snapshot.rate;
        }
        const bool resumed = snapshot.state == PlaybackState::Playing && !m_playing;
        const bool forceSeek = m_forceSeek;
        m_forceSeek = false;
        m_playing = snapshot.state == PlaybackState::Playing;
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
            if (entry.activeClip.clip.assetId != clip.clip.assetId)
            {
                if (entry.decoder) entry.decoder->Close();
                if (m_mixer && entry.mixerSource >= 0) m_mixer->ReleaseSource(entry.mixerSource);
                m_entries.erase(found);
                if (!OpenEntry(clip, key)) allReady = false;
                continue;
            }
            if (entry.failed) { allReady = false; continue; }
            const auto decoderStatus = entry.decoder->GetStatus();
            if (decoderStatus.state == Media::DecoderState::Failed ||
                decoderStatus.state == Media::DecoderState::Closed)
            {
                entry.failed = true;
                ++m_failedDecoders;
                allReady = false;
                continue;
            }
            const Tick timelineNow = snapshot.position;
            if (resumed)
            {
                entry.pendingAudio.clear();
                if (!entry.decoder->Seek(clip.sourcePosition)) allReady = false;
                entry.activeClip = clip;
                entry.lastTimelinePosition = timelineNow;
                entry.lastSourcePosition = clip.sourcePosition;
                continue;
            }
            const long double expected = static_cast<long double>(entry.lastSourcePosition) +
                static_cast<long double>(timelineNow - entry.lastTimelinePosition) * clip.clip.playbackRate;
            const long double difference = std::abs(expected - static_cast<long double>(clip.sourcePosition));
            constexpr Tick discontinuityTolerance = TicksPerSecond / 20;
            if (forceSeek || difference > static_cast<long double>(discontinuityTolerance) ||
                clip.sourcePosition < entry.lastSourcePosition)
            {
                entry.pendingAudio.clear();
                if (!entry.decoder->Seek(clip.sourcePosition)) allReady = false;
            }
            entry.activeClip = clip;
            entry.lastTimelinePosition = timelineNow;
            entry.lastSourcePosition = clip.sourcePosition;
        }
        // A transition is schedulable only when both referenced video clips
        // have live decoder entries. The compositor consumes these same entries
        // through TryGetVideoFrame, so preview never substitutes unrelated frames.
        for (const auto& transition : snapshot.activeTransitions)
        {
            const auto outgoing = m_entries.find(Key(transition.outgoing));
            const auto incoming = m_entries.find(Key(transition.incoming));
            if (outgoing == m_entries.end() || incoming == m_entries.end() ||
                outgoing->second->failed || incoming->second->failed)
                allReady = false;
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
        if (!m_playing || (m_mixer != nullptr && m_mixer != &mixer)) return 0;
        m_mixer = &mixer;
        std::size_t submitted = 0;
        // Solo is evaluated over the currently active audio entries. Track
        // controls are re-read at submission time so edits made while decoding
        // blocks are queued still affect blocks that have not reached the device.
        const bool anyAudioSolo = std::any_of(m_entries.begin(), m_entries.end(),
            [](const auto& pair) {
                return pair.second && pair.second->kind == Media::DecoderStreamKind::Audio &&
                    !pair.second->failed && pair.second->activeClip.track.enabled &&
                    pair.second->activeClip.track.solo;
            });
        for (auto& pair : m_entries)
        {
            auto& entry = *pair.second;
            if (entry.failed || entry.kind != Media::DecoderStreamKind::Audio) continue;
            if (entry.mixerSource < 0)
            {
                entry.mixerSource = mixer.AcquireSource();
                if (entry.mixerSource < 0) { entry.failed = true; ++m_failedDecoders; continue; }
            }
            std::uint32_t blockSampleRate = m_audioSampleRate;
            const double effectiveStretchRate =
                entry.activeClip.clip.playbackRate * m_timelinePlaybackRate;
            if (m_pitchPreservationEnabled)
            {
                const long double adjustedRate =
                    static_cast<long double>(m_audioSampleRate) / m_timelinePlaybackRate;
                if (!std::isfinite(effectiveStretchRate) || effectiveStretchRate < 0.05 ||
                    effectiveStretchRate > 8.0 ||
                    adjustedRate < 1.0L ||
                    adjustedRate > static_cast<long double>((std::numeric_limits<std::uint32_t>::max)()))
                {
                    entry.failed = true;
                    ++m_failedDecoders;
                    continue;
                }
                blockSampleRate = static_cast<std::uint32_t>(std::llround(adjustedRate));
            }
            const auto submitPending = [&]() {
                while (!entry.pendingAudio.empty())
                {
                    const auto& pending = entry.pendingAudio.front();
                    const Tick localPosition = (std::max<Tick>)(0,
                        pending.pts - entry.activeClip.clip.timelineStart);
                    const bool suppressed = !entry.activeClip.track.enabled ||
                        entry.activeClip.track.muted ||
                        (anyAudioSolo && !entry.activeClip.track.solo);
                    const float volume = suppressed ? 0.0f : std::clamp(
                        AutomationValue(entry.activeClip.clip, ClipProperty::Volume,
                            localPosition, 1.0f) * entry.activeClip.track.volume,
                        0.0f, 8.0f);
                    const float pan = std::clamp(
                        AutomationValue(entry.activeClip.clip, ClipProperty::Pan,
                            localPosition, 0.0f) + entry.activeClip.track.pan,
                        -1.0f, 1.0f);
                    if (!mixer.Submit(entry.mixerSource, pending.pts, pending.samples.data(),
                        pending.frames, blockSampleRate, m_audioChannels, volume, pan))
                        break;
                    ++submitted;
                    entry.pendingAudio.pop_front();
                }
            };
            submitPending();
            if (!entry.pendingAudio.empty()) continue;

            for (std::size_t blockIndex = 0; blockIndex < maxBlocksPerClip; ++blockIndex)
            {
                Media::DecodedSample block;
                if (!entry.decoder->TryPopAudioBlockForClip(entry.activeClip, block)) break;
                if (block.kind != Media::DecoderStreamKind::Audio || block.sampleRate != m_audioSampleRate ||
                    block.channels != m_audioChannels || block.bytesPerSample != sizeof(float) ||
                    block.data.empty() || block.data.size() % (m_audioChannels * sizeof(float)) != 0)
                {
                    entry.failed = true;
                    entry.pendingAudio.clear();
                    ++m_failedDecoders;
                    break;
                }
                auto sourceFrames = static_cast<std::uint32_t>(
                    block.data.size() / (m_audioChannels * sizeof(float)));
                if (sourceFrames == 0 || !std::isfinite(entry.activeClip.clip.playbackRate) ||
                    entry.activeClip.clip.playbackRate <= 0.0) continue;

                const Tick clipSourceIn = entry.activeClip.clip.sourceIn;
                const Tick clipSourceOut = entry.activeClip.clip.sourceOut;
                const Tick effectiveSourceStart = (std::max)(block.presentationTime, clipSourceIn);
                if (block.presentationTime < 0 || effectiveSourceStart >= clipSourceOut) continue;
                const auto trimStart = static_cast<std::uint64_t>(
                    std::ceil((static_cast<long double>(effectiveSourceStart - block.presentationTime) *
                        m_audioSampleRate) / TicksPerSecond));
                if (trimStart >= sourceFrames) continue;
                const Tick availableSourceTicks = clipSourceOut - effectiveSourceStart;
                const auto clipRemainingFrames = static_cast<std::uint64_t>(
                    (static_cast<long double>(availableSourceTicks) * m_audioSampleRate) / TicksPerSecond);
                sourceFrames = static_cast<std::uint32_t>((std::min<std::uint64_t>)(
                    sourceFrames - trimStart, clipRemainingFrames));
                if (sourceFrames == 0) continue;
                const Tick adjustedSourcePts = (std::max)(clipSourceIn, block.presentationTime + static_cast<Tick>(
                    (trimStart * static_cast<std::uint64_t>(TicksPerSecond)) / m_audioSampleRate));
                const long double timelineStartValue =
                    static_cast<long double>(entry.activeClip.clip.timelineStart) +
                    (static_cast<long double>(adjustedSourcePts) - clipSourceIn) /
                        entry.activeClip.clip.playbackRate;
                if (!std::isfinite(timelineStartValue) || timelineStartValue < 0.0L ||
                    timelineStartValue > static_cast<long double>((std::numeric_limits<Tick>::max)()))
                    continue;
                const Tick timelineStart = static_cast<Tick>(std::llround(timelineStartValue));
                const auto* sourceSamples = reinterpret_cast<const float*>(block.data.data()) +
                    static_cast<std::size_t>(trimStart) * m_audioChannels;
                std::vector<float> pitchPreservedSamples;
                const float* outputSamples = sourceSamples;
                std::uint64_t outputFrames = 0;
                if (m_pitchPreservationEnabled)
                {
                    if (!Audio::PitchPreservationEngine::Process(sourceSamples, sourceFrames,
                        m_audioChannels, m_audioSampleRate, effectiveStretchRate,
                        pitchPreservedSamples))
                    {
                        entry.failed = true;
                        entry.pendingAudio.clear();
                        ++m_failedDecoders;
                        break;
                    }
                    outputSamples = pitchPreservedSamples.data();
                    outputFrames = pitchPreservedSamples.size() / m_audioChannels;
                }
                else
                {
                    const long double outputFrameCountValue =
                        static_cast<long double>(sourceFrames) / entry.activeClip.clip.playbackRate;
                    if (!std::isfinite(outputFrameCountValue) || outputFrameCountValue <= 0.0L ||
                        outputFrameCountValue > 10000000.0L) continue;
                    outputFrames = static_cast<std::uint64_t>(std::llround(outputFrameCountValue));
                }
                if (outputFrames == 0 || outputFrames > 10000000ULL) continue;

                for (std::uint64_t outputOffset = 0; outputOffset < outputFrames;)
                {
                    entry.pendingAudio.emplace_back();
                    auto& pending = entry.pendingAudio.back();
                    const auto chunkFrames = static_cast<std::uint32_t>((std::min<std::uint64_t>)(
                        Audio::TimelineAudioMixer::MaxFramesPerBlock, outputFrames - outputOffset));
                    pending.frames = chunkFrames;
                    pending.pts = timelineStart + static_cast<Tick>(
                        (outputOffset * static_cast<std::uint64_t>(TicksPerSecond)) / blockSampleRate);
                    const Tick localPosition = (std::max<Tick>)(0, pending.pts -
                        entry.activeClip.clip.timelineStart);
                    pending.volume = std::clamp(
                        AutomationValue(entry.activeClip.clip, ClipProperty::Volume,
                            localPosition, 1.0f) * entry.activeClip.track.volume,
                        0.0f, 8.0f);
                    pending.pan = std::clamp(
                        AutomationValue(entry.activeClip.clip, ClipProperty::Pan,
                            localPosition, 0.0f) + entry.activeClip.track.pan,
                        -1.0f, 1.0f);

                    for (std::uint32_t frame = 0; frame < chunkFrames; ++frame)
                    {
                        const auto processedFrame = static_cast<std::size_t>(outputOffset + frame);
                        for (std::uint32_t channel = 0; channel < Audio::TimelineAudioMixer::OutputChannels; ++channel)
                        {
                            const auto sourceIndex = processedFrame * m_audioChannels + channel;
                            const Tick framePts = pending.pts + static_cast<Tick>(
                                (static_cast<std::uint64_t>(frame) * TicksPerSecond) / blockSampleRate);
                            const Tick frameLocalPosition = (std::max<Tick>)(0,
                                framePts - entry.activeClip.clip.timelineStart);
                            const float fadeIn = std::clamp(AutomationValue(entry.activeClip.clip,
                                ClipProperty::AudioFadeIn, frameLocalPosition, 1.0f), 0.0f, 1.0f);
                            const float fadeOut = std::clamp(AutomationValue(entry.activeClip.clip,
                                ClipProperty::AudioFadeOut, frameLocalPosition, 1.0f), 0.0f, 1.0f);
                            pending.samples[static_cast<std::size_t>(frame) * 2 + channel] =
                                outputSamples[sourceIndex] * fadeIn * fadeOut;
                        }
                    }
                    outputOffset += chunkFrames;
                    submitPending();
                    if (!entry.pendingAudio.empty()) break;
                }
                if (!entry.pendingAudio.empty()) break;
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
        m_playing = false;
    }

    std::size_t TimelinePlaybackScheduler::ActiveDecoderCount() const noexcept
    {
        return static_cast<std::size_t>(std::count_if(m_entries.begin(), m_entries.end(),
            [](const auto& entry) { return entry.second && entry.second->decoder && !entry.second->failed; }));
    }

    std::size_t TimelinePlaybackScheduler::FailedDecoderCount() const noexcept { return m_failedDecoders; }
}
