#pragma once

#include "GPlatform/Audio/AudioEngine.hpp"

namespace GPlatform::Audio {

// Level 7 Android lifecycle adapter around the existing AudioEngine. It does not
// introduce a second mixer or audio graph. The engine's existing miniaudio device
// backend owns native Android output; interruption reasons are independently gated.
class AndroidAudioDevice final {
public:
    explicit AndroidAudioDevice(AudioEngine& engine) noexcept : m_engine(engine) {}
    AndroidAudioDevice(const AndroidAudioDevice&) = delete;
    AndroidAudioDevice& operator=(const AndroidAudioDevice&) = delete;

    [[nodiscard]] bool Start(const AudioEngineConfig& config = {}) {
        if (m_engine.IsInitialized()) return true;
        AudioEngineConfig deviceConfig = config;
        deviceConfig.noDevice = false;
        return m_engine.Initialize(deviceConfig);
    }

    [[nodiscard]] bool SetApplicationPaused(bool paused) noexcept {
        return m_engine.IsInitialized() &&
            m_engine.SetInterruptionActive(AudioInterruptionReason::SystemSuspended, paused);
    }

    [[nodiscard]] bool SetWindowFocused(bool focused) noexcept {
        return m_engine.IsInitialized() &&
            m_engine.SetInterruptionActive(AudioInterruptionReason::ApplicationFocusLost, !focused);
    }

    void Stop() noexcept {
        if (m_engine.IsInitialized()) m_engine.Shutdown();
    }

    [[nodiscard]] bool IsRunning() const noexcept { return m_engine.IsInitialized(); }
    [[nodiscard]] AudioFormatInfo OutputFormat() const noexcept { return m_engine.GetOutputFormat(); }
    [[nodiscard]] AudioDeviceRecoveryStats RecoveryStats() const noexcept {
        return m_engine.GetDeviceRecoveryStats();
    }
    [[nodiscard]] AudioInterruptionStats InterruptionStats() const noexcept {
        return m_engine.GetInterruptionStats();
    }

private:
    AudioEngine& m_engine;
};

} // namespace GPlatform::Audio
