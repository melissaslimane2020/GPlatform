#include "GPlatform/Timeline/TimelinePlaybackRuntime.hpp"
#include "GPlatform/Renderer/D3D11Viewport.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <system_error>
#include <utility>

namespace GPlatform::Timeline
{
    TimelinePlaybackRuntime::TimelinePlaybackRuntime(TimelineEngine& timeline,
        const Project::AssetRegistry& assets, std::filesystem::path projectRoot,
        Audio::AudioEngine& audioEngine, Audio::TimelineAudioMixer& mixer,
        Renderer::D3D11Viewport& viewport, TimelinePlaybackRuntimeConfig config,
        Core::EventBus* gameplayEvents)
        : m_timeline(timeline), m_assets(assets), m_projectRoot(std::move(projectRoot)),
          m_audioEngine(audioEngine), m_mixer(mixer), m_viewport(&viewport),
          m_config(config), m_gameplayEvents(gameplayEvents), m_controller(m_timeline),
          m_scheduler([this](const std::string& assetId)
          {
              return ResolveAssetPath(m_assets, m_projectRoot, assetId);
          }, config.audioSampleRate, config.audioChannels),
          m_visualEffects(m_videoComposer),
          m_audioBridge(m_audioEngine, m_mixer, config.audioSampleRate),
          m_ownerThread(std::this_thread::get_id())
    {
    }

    TimelinePlaybackRuntime::~TimelinePlaybackRuntime()
    {
        Shutdown();
    }

    bool TimelinePlaybackRuntime::OnOwnerThread() const noexcept
    {
        return std::this_thread::get_id() == m_ownerThread;
    }

    std::filesystem::path TimelinePlaybackRuntime::ResolveAssetPath(
        const Project::AssetRegistry& registry, const std::filesystem::path& projectRoot,
        const std::string& assetId) noexcept
    {
        try
        {
            if (assetId.empty() || projectRoot.empty()) return {};
            const auto* asset = registry.FindById(assetId);
            if (!asset || (asset->type != Project::AssetType::Audio &&
                asset->type != Project::AssetType::Video)) return {};

            const auto relative = asset->relativePath.lexically_normal();
            if (relative.empty() || relative.is_absolute() || relative.has_root_name()) return {};
            for (const auto& component : relative)
                if (component == L".." || component == L".") return {};

            std::error_code error;
            const auto canonicalRoot = std::filesystem::weakly_canonical(projectRoot, error);
            if (error || canonicalRoot.empty()) return {};
            const auto candidate = std::filesystem::weakly_canonical(canonicalRoot / relative, error);
            if (error || candidate.empty() || !std::filesystem::is_regular_file(candidate, error) || error)
                return {};

            const auto within = candidate.lexically_relative(canonicalRoot);
            if (within.empty() || within.is_absolute()) return {};
            for (const auto& component : within)
                if (component == L"..") return {};
            return candidate;
        }
        catch (...)
        {
            return {};
        }
    }

    bool TimelinePlaybackRuntime::Initialize() noexcept
    {
        if (!OnOwnerThread())
        {
            m_lastError = TimelinePlaybackRuntimeError::WrongThread;
            return false;
        }
        if (m_initialized) return true;
        if (!m_audioEngine.IsInitialized())
        {
            m_lastError = TimelinePlaybackRuntimeError::AudioEngineUnavailable;
            return false;
        }
        if (m_config.audioSampleRate == 0 ||
            m_config.audioChannels != Audio::TimelineAudioMixer::OutputChannels ||
            m_config.maxAudioBlocksPerClipPerUpdate == 0 ||
            m_audioEngine.GetSampleRate() != m_config.audioSampleRate ||
            m_audioEngine.GetChannels() != m_config.audioChannels)
        {
            m_lastError = TimelinePlaybackRuntimeError::InvalidConfiguration;
            return false;
        }

        try
        {
            const auto snapshot = m_controller.Snapshot();
            if (!m_audioBridge.Attach(snapshot))
            {
                m_lastError = TimelinePlaybackRuntimeError::AudioAttachFailed;
                return false;
            }
            m_initialized = true;
            m_lastError = TimelinePlaybackRuntimeError::None;
            return true;
        }
        catch (...)
        {
            m_audioBridge.Detach();
            m_lastError = TimelinePlaybackRuntimeError::AudioAttachFailed;
            return false;
        }
    }

    bool TimelinePlaybackRuntime::Play() noexcept
    {
        if (!OnOwnerThread()) { m_lastError = TimelinePlaybackRuntimeError::WrongThread; return false; }
        if (!m_initialized && !Initialize()) return false;
        try { return m_controller.Play(); }
        catch (...) { m_lastError = TimelinePlaybackRuntimeError::AssetOrDecoderFailure; return false; }
    }

    void TimelinePlaybackRuntime::Pause() noexcept
    {
        if (!OnOwnerThread()) { m_lastError = TimelinePlaybackRuntimeError::WrongThread; return; }
        try { m_controller.Pause(); }
        catch (...) { m_lastError = TimelinePlaybackRuntimeError::AssetOrDecoderFailure; }
    }

    void TimelinePlaybackRuntime::Stop() noexcept
    {
        if (!OnOwnerThread()) { m_lastError = TimelinePlaybackRuntimeError::WrongThread; return; }
        try { m_controller.Stop(); m_lastGameplayEventPosition = m_controller.Snapshot().position; }
        catch (...) { m_lastError = TimelinePlaybackRuntimeError::AssetOrDecoderFailure; }
    }

    bool TimelinePlaybackRuntime::Seek(Tick position) noexcept
    {
        if (!OnOwnerThread()) { m_lastError = TimelinePlaybackRuntimeError::WrongThread; return false; }
        try
        {
            const bool sought = m_controller.Seek(position);
            if (sought)
            {
                m_lastGameplayEventPosition = position;
                m_scheduler.InvalidateForSeek();
                if (m_initialized) m_audioBridge.ForceResynchronize(m_controller.Snapshot());
            }
            return sought;
        }
        catch (...) { m_lastError = TimelinePlaybackRuntimeError::AssetOrDecoderFailure; return false; }
    }

    bool TimelinePlaybackRuntime::SeekFrame(std::uint64_t frame) noexcept
    {
        if (!OnOwnerThread()) { m_lastError = TimelinePlaybackRuntimeError::WrongThread; return false; }
        try
        {
            const bool sought = m_controller.SeekFrame(frame);
            if (sought)
            {
                m_lastGameplayEventPosition = m_controller.Snapshot().position;
                m_scheduler.InvalidateForSeek();
                if (m_initialized) m_audioBridge.ForceResynchronize(m_controller.Snapshot());
            }
            return sought;
        }
        catch (...) { m_lastError = TimelinePlaybackRuntimeError::AssetOrDecoderFailure; return false; }
    }

    bool TimelinePlaybackRuntime::BeginScrub() noexcept
    {
        if (!OnOwnerThread()) { m_lastError = TimelinePlaybackRuntimeError::WrongThread; return false; }
        try
        {
            const bool began = m_controller.BeginScrub();
            if (began && m_initialized) m_audioBridge.ForceResynchronize(m_controller.Snapshot());
            return began;
        }
        catch (...) { m_lastError = TimelinePlaybackRuntimeError::AssetOrDecoderFailure; return false; }
    }

    bool TimelinePlaybackRuntime::ScrubTo(Tick position, bool snapToFrame) noexcept
    {
        if (!OnOwnerThread()) { m_lastError = TimelinePlaybackRuntimeError::WrongThread; return false; }
        try
        {
            const bool scrubbed = m_controller.ScrubTo(position, snapToFrame);
            if (scrubbed)
            {
                m_lastGameplayEventPosition = m_controller.Snapshot().position;
                m_scheduler.InvalidateForSeek();
                if (m_initialized) m_audioBridge.ForceResynchronize(m_controller.Snapshot());
            }
            return scrubbed;
        }
        catch (...) { m_lastError = TimelinePlaybackRuntimeError::AssetOrDecoderFailure; return false; }
    }

    bool TimelinePlaybackRuntime::ScrubToFrame(std::uint64_t frame) noexcept
    {
        if (!OnOwnerThread()) { m_lastError = TimelinePlaybackRuntimeError::WrongThread; return false; }
        try
        {
            const bool scrubbed = m_controller.ScrubToFrame(frame);
            if (scrubbed)
            {
                m_lastGameplayEventPosition = m_controller.Snapshot().position;
                m_scheduler.InvalidateForSeek();
                if (m_initialized) m_audioBridge.ForceResynchronize(m_controller.Snapshot());
            }
            return scrubbed;
        }
        catch (...) { m_lastError = TimelinePlaybackRuntimeError::AssetOrDecoderFailure; return false; }
    }

    bool TimelinePlaybackRuntime::EndScrub(bool resumePlayback) noexcept
    {
        if (!OnOwnerThread()) { m_lastError = TimelinePlaybackRuntimeError::WrongThread; return false; }
        try
        {
            const bool ended = m_controller.EndScrub(resumePlayback);
            if (ended)
            {
                m_scheduler.InvalidateForSeek();
                if (m_initialized) m_audioBridge.ForceResynchronize(m_controller.Snapshot());
            }
            return ended;
        }
        catch (...) { m_lastError = TimelinePlaybackRuntimeError::AssetOrDecoderFailure; return false; }
    }

    bool TimelinePlaybackRuntime::SetRate(double rate) noexcept
    {
        if (!OnOwnerThread()) { m_lastError = TimelinePlaybackRuntimeError::WrongThread; return false; }
        try { return m_controller.SetRate(rate); }
        catch (...) { m_lastError = TimelinePlaybackRuntimeError::AssetOrDecoderFailure; return false; }
    }

    bool TimelinePlaybackRuntime::SetPitchPreservationEnabled(bool enabled) noexcept
    {
        if (!OnOwnerThread()) { m_lastError = TimelinePlaybackRuntimeError::WrongThread; return false; }
        m_scheduler.SetPitchPreservationEnabled(enabled);
        if (m_initialized) m_audioBridge.ForceResynchronize(m_controller.Snapshot());
        return true;
    }

    bool TimelinePlaybackRuntime::SetVisualEffects(std::vector<TimelineVisualEffect> effects) noexcept
    {
        if (!OnOwnerThread()) { m_lastError = TimelinePlaybackRuntimeError::WrongThread; return false; }
        for (const auto& effect : effects)
        {
            if (!std::isfinite(effect.intensity) || !std::isfinite(effect.secondary) ||
                static_cast<unsigned>(effect.type) > static_cast<unsigned>(TimelineVisualEffectType::Sharpen))
                return false;
            switch (effect.type)
            {
            case TimelineVisualEffectType::Exposure:
                if (effect.intensity < -16.0 || effect.intensity > 16.0) return false;
                break;
            case TimelineVisualEffectType::BrightnessContrast:
                if (effect.intensity < -1.0 || effect.intensity > 1.0 ||
                    effect.secondary < 0.0 || effect.secondary > 4.0) return false;
                break;
            case TimelineVisualEffectType::Saturation:
                if (effect.intensity < 0.0 || effect.intensity > 2.0) return false;
                break;
            case TimelineVisualEffectType::Gamma:
                if (effect.intensity < 0.1 || effect.intensity > 4.0) return false;
                break;
            case TimelineVisualEffectType::GaussianBlur:
            case TimelineVisualEffectType::Sharpen:
                if (effect.intensity < 0.0 || effect.intensity > (effect.type == TimelineVisualEffectType::Sharpen ? 2.0 : 8.0)) return false;
                break;
            case TimelineVisualEffectType::Vignette:
                if (effect.intensity < 0.0 || effect.intensity > 1.0) return false;
                break;
            }
        }
        m_visualEffectStack = std::move(effects);
        return true;
    }

    void TimelinePlaybackRuntime::SetLooping(bool enabled) noexcept
    {
        if (!OnOwnerThread()) { m_lastError = TimelinePlaybackRuntimeError::WrongThread; return; }
        m_controller.SetLooping(enabled);
    }

    TimelinePlaybackRuntimeStatus TimelinePlaybackRuntime::Update() noexcept
    {
        TimelinePlaybackRuntimeStatus status;
        status.initialized = m_initialized;
        status.audioAttached = m_audioBridge.IsAttached();
        if (!OnOwnerThread())
        {
            status.error = TimelinePlaybackRuntimeError::WrongThread;
            return status;
        }
        if (!m_initialized)
        {
            status.error = m_lastError == TimelinePlaybackRuntimeError::None
                ? TimelinePlaybackRuntimeError::AudioEngineUnavailable : m_lastError;
            return status;
        }

        try
        {
            status.playback = m_controller.Update();

            // Timeline point markers are dispatched on the playback control thread.
            // Seeking deliberately re-anchors the cursor (Seek()) and does not synthesize events.
            if (m_gameplayEvents != nullptr && status.playback.state == PlaybackState::Playing)
            {
                const auto timelineState = m_timeline.Snapshot();
                const Tick current = status.playback.position;
                const Tick previous = m_lastGameplayEventPosition;
                const auto publishCrossed = [&](Tick beginExclusive, Tick endInclusive)
                {
                    if (endInclusive < beginExclusive) return;
                    for (const auto& marker : timelineState.markers)
                    {
                        if (marker.duration == 0 && marker.position > beginExclusive &&
                            marker.position <= endInclusive)
                            m_gameplayEvents->Publish(TimelineGameplayMarkerEvent{
                                marker.id, marker.name, marker.position});
                    }
                };
                if (current >= previous)
                    publishCrossed(previous, current);
                else
                {
                    // A wrapped playhead crosses the end of the range and resumes at its in-point.
                    const Tick inPoint = timelineState.outPoint > timelineState.inPoint
                        ? timelineState.inPoint : 0;
                    const Tick outPoint = timelineState.outPoint > timelineState.inPoint
                        ? timelineState.outPoint : timelineState.duration;
                    publishCrossed(previous, outPoint);
                    for (const auto& marker : timelineState.markers)
                        if (marker.duration == 0 && marker.position >= inPoint &&
                            marker.position <= current)
                            m_gameplayEvents->Publish(TimelineGameplayMarkerEvent{
                                marker.id, marker.name, marker.position});
                }
                m_lastGameplayEventPosition = current;
            }

            // Quiesce the audio callback before the scheduler retires mixer source
            // handles on terminal states. The ordered update/synchronize/pump
            // sequence below remains the single normal playback path.
            if (status.playback.state == PlaybackState::Stopped ||
                status.playback.state == PlaybackState::Ended)
                m_audioBridge.Synchronize(status.playback);

            status.schedulerReady = m_scheduler.Update(status.playback);
            m_audioBridge.Synchronize(status.playback);

            if (status.playback.state == PlaybackState::Playing)
                status.audioBlocksSubmitted = m_scheduler.PumpAudio(
                    m_mixer, m_config.maxAudioBlocksPerClipPerUpdate);

            if (m_viewport != nullptr)
            {
                if (status.playback.state == PlaybackState::Stopped ||
                    status.playback.state == PlaybackState::Ended)
                {
                    m_viewport->SetVideoPreviewFrame(nullptr);
                }
                else
                {
                    Media::DecodedSample composed;
                    const bool evaluated = m_visualEffects.EvaluateTimelineFrame(
                        m_timeline, status.playback.position,
                        [this](const ActiveClip& clip, Media::DecodedSample& frame) {
                            return m_scheduler.TryGetVideoFrame(clip, frame);
                        }, m_visualEffectStack, composed);
                    if (evaluated)
                    {
                        m_viewport->SetVideoPreviewFrame(
                            std::make_shared<Media::DecodedSample>(std::move(composed)));
                        status.videoFramesSubmitted = 1;
                    }

                }
            }

            status.activeDecoders = m_scheduler.ActiveDecoderCount();
            status.failedDecoders = m_scheduler.FailedDecoderCount();
            status.audioAttached = m_audioBridge.IsAttached();
            status.synchronization = m_audioBridge.GetSynchronizationStats();
            status.initialized = m_initialized;
            if (!status.schedulerReady)
                m_lastError = TimelinePlaybackRuntimeError::AssetOrDecoderFailure;
            else if (m_lastError == TimelinePlaybackRuntimeError::AssetOrDecoderFailure)
                m_lastError = TimelinePlaybackRuntimeError::None;
            status.error = m_lastError;
            return status;
        }
        catch (...)
        {
            m_audioBridge.Synchronize(PlaybackSnapshot{});
            m_scheduler.Shutdown();
            status.error = TimelinePlaybackRuntimeError::AssetOrDecoderFailure;
            status.initialized = m_initialized;
            status.audioAttached = m_audioBridge.IsAttached();
            return status;
        }
    }

    void TimelinePlaybackRuntime::DetachViewport() noexcept
    {
        if (!OnOwnerThread()) { m_lastError = TimelinePlaybackRuntimeError::WrongThread; return; }
        if (m_viewport)
        {
            m_viewport->SetVideoPreviewFrame(nullptr);
            m_viewport = nullptr;
        }
    }

    void TimelinePlaybackRuntime::Shutdown() noexcept
    {
        // Shutdown is also the destructor path and may run on a non-UI control
        // thread. It never waits from the real-time callback; Detach provides
        // the callback barrier before scheduler/source destruction.
        // Detach the callback first: no audio callback may retain a pointer to
        // the mixer after this point. Decoder/source teardown follows the barrier.
        m_audioBridge.Detach();
        m_scheduler.Shutdown();
        if (m_viewport) m_viewport->SetVideoPreviewFrame(nullptr);
        m_initialized = false;
    }
}
