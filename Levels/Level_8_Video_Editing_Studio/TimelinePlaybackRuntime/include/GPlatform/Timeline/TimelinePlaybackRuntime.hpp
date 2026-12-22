#pragma once

#include "GPlatform/Audio/TimelineAudioMixer.hpp"
#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Project/AssetRegistry.hpp"
#include "GPlatform/Timeline/TimelinePlaybackScheduler.hpp"
#include "GPlatform/Timeline/TimelineVideoCompositionRuntime.hpp"
#include "GPlatform/Timeline/TimelineVisualEffectsEngine.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <thread>
#include <vector>
#include <string>

namespace GPlatform::Renderer { class D3D11Viewport; }

namespace GPlatform::Timeline
{
    struct TimelinePlaybackRuntimeConfig
    {
        std::uint32_t audioSampleRate = 48000;
        std::uint32_t audioChannels = 2;
        std::size_t maxAudioBlocksPerClipPerUpdate = 4;
    };

    enum class TimelinePlaybackRuntimeError : std::uint8_t
    {
        None,
        WrongThread,
        AudioEngineUnavailable,
        InvalidConfiguration,
        AudioAttachFailed,
        AssetOrDecoderFailure
    };

    struct TimelineGameplayMarkerEvent
    {
        std::string markerId;
        std::string name;
        Tick position = 0;
    };

    struct TimelinePlaybackRuntimeStatus
    {
        PlaybackSnapshot playback;
        TimelinePlaybackRuntimeError error = TimelinePlaybackRuntimeError::None;
        bool initialized = false;
        bool schedulerReady = true;
        bool audioAttached = false;
        std::size_t audioBlocksSubmitted = 0;
        std::size_t videoFramesSubmitted = 0;
        std::size_t activeDecoders = 0;
        std::size_t failedDecoders = 0;
        Audio::TimelineAudioOutputBridge::SynchronizationStats synchronization{};
    };

    // Owns the control-thread orchestration of timeline, decoders, audio bridge,
    // and viewport frame handoff. The referenced engine, mixer, registry and
    // viewport must outlive this object; call DetachViewport before destroying
    // the viewport and Shutdown before destroying the audio engine or mixer.
    class TimelinePlaybackRuntime final
    {
    public:
        TimelinePlaybackRuntime(TimelineEngine& timeline,
            const Project::AssetRegistry& assets, std::filesystem::path projectRoot,
            Audio::AudioEngine& audioEngine, Audio::TimelineAudioMixer& mixer,
            Renderer::D3D11Viewport& viewport,
            TimelinePlaybackRuntimeConfig config = {}, Core::EventBus* gameplayEvents = nullptr);
        ~TimelinePlaybackRuntime();

        TimelinePlaybackRuntime(const TimelinePlaybackRuntime&) = delete;
        TimelinePlaybackRuntime& operator=(const TimelinePlaybackRuntime&) = delete;

        [[nodiscard]] bool Initialize() noexcept;
        [[nodiscard]] bool Play() noexcept;
        void Pause() noexcept;
        void Stop() noexcept;
        [[nodiscard]] bool Seek(Tick position) noexcept;
        [[nodiscard]] bool SeekFrame(std::uint64_t frame) noexcept;
        [[nodiscard]] bool BeginScrub() noexcept;
        [[nodiscard]] bool ScrubTo(Tick position, bool snapToFrame = false) noexcept;
        [[nodiscard]] bool ScrubToFrame(std::uint64_t frame) noexcept;
        [[nodiscard]] bool EndScrub(bool resumePlayback = true) noexcept;
        [[nodiscard]] bool SetRate(double rate) noexcept;
        [[nodiscard]] bool SetPitchPreservationEnabled(bool enabled) noexcept;
        [[nodiscard]] bool IsPitchPreservationEnabled() const noexcept { return m_scheduler.IsPitchPreservationEnabled(); }
        void SetLooping(bool enabled) noexcept;
        [[nodiscard]] bool SetVisualEffects(std::vector<TimelineVisualEffect> effects) noexcept;

        // Call once per application/editor update tick on the construction thread.
        [[nodiscard]] TimelinePlaybackRuntimeStatus Update() noexcept;

        // Must be called before D3D11Viewport::Destroy or viewport destruction.
        void DetachViewport() noexcept;
        // Must be called before AudioEngine::Shutdown or mixer destruction.
        void Shutdown() noexcept;

        [[nodiscard]] bool IsInitialized() const noexcept { return m_initialized; }
        [[nodiscard]] PlaybackSnapshot Snapshot() const { return m_controller.Snapshot(); }

        [[nodiscard]] static std::filesystem::path ResolveAssetPath(
            const Project::AssetRegistry& registry, const std::filesystem::path& projectRoot,
            const std::string& assetId) noexcept;

    private:
        [[nodiscard]] bool OnOwnerThread() const noexcept;

        TimelineEngine& m_timeline;
        const Project::AssetRegistry& m_assets;
        std::filesystem::path m_projectRoot;
        Audio::AudioEngine& m_audioEngine;
        Audio::TimelineAudioMixer& m_mixer;
        Renderer::D3D11Viewport* m_viewport = nullptr;
        TimelinePlaybackRuntimeConfig m_config;
        Core::EventBus* m_gameplayEvents = nullptr;
        Tick m_lastGameplayEventPosition = 0;
        PlaybackController m_controller;
        TimelinePlaybackScheduler m_scheduler;
        TimelineVideoCompositionRuntime m_videoComposer;
        TimelineVisualEffectsEngine m_visualEffects;
        std::vector<TimelineVisualEffect> m_visualEffectStack;
        Audio::TimelineAudioOutputBridge m_audioBridge;
        std::thread::id m_ownerThread;
        bool m_initialized = false;
        TimelinePlaybackRuntimeError m_lastError = TimelinePlaybackRuntimeError::None;
    };
}
