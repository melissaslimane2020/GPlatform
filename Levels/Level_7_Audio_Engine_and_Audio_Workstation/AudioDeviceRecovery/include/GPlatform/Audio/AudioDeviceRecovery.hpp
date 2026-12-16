#pragma once
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace GPlatform::Audio {
enum class AudioInterruptionReason : std::uint8_t { ApplicationFocusLost = 1, SystemSuspended = 2 };
struct AudioDeviceRecoveryStats {
    std::uint64_t detectionPasses = 0;
    std::uint64_t recoveryAttempts = 0;
    std::uint64_t successfulRecoveries = 0;
    std::uint64_t failedRecoveries = 0;
    bool monitoring = false;
    bool deviceStarted = false;
};
struct AudioInterruptionStats {
    std::uint64_t interruptionsStarted = 0;
    std::uint64_t interruptionsEnded = 0;
    std::uint32_t activeReasons = 0;
    bool interrupted = false;
};

enum class AudioDeviceProbeResult : std::uint8_t { Unavailable, Started, Stopped, Interrupted };

// Owns the device-loss monitor, bounded retry backoff, and recovery telemetry.
// Probe/recovery callbacks run on the monitor thread and must serialize access
// to the native backend through the owning engine.
class AudioInterruptionController final {
public:
    using Transition = std::function<bool(bool interrupted)>;
    [[nodiscard]] bool SetActive(AudioInterruptionReason reason, bool active, Transition transition) noexcept;
    [[nodiscard]] AudioInterruptionStats GetStats() const noexcept;
    [[nodiscard]] bool IsInterrupted() const noexcept;
    void Reset() noexcept;
private:
    mutable std::mutex m_mutex;
    std::mutex m_transitionMutex;
    AudioInterruptionStats m_stats{};
};

class AudioDeviceRecoveryMonitor final {
public:
    using Probe = std::function<AudioDeviceProbeResult()>;
    using Recover = std::function<std::string()>;

    AudioDeviceRecoveryMonitor() = default;
    ~AudioDeviceRecoveryMonitor();
    AudioDeviceRecoveryMonitor(const AudioDeviceRecoveryMonitor&) = delete;
    AudioDeviceRecoveryMonitor& operator=(const AudioDeviceRecoveryMonitor&) = delete;

    [[nodiscard]] bool Start(Probe probe, Recover recover) noexcept;
    void Stop() noexcept;
    void Reset() noexcept;
    [[nodiscard]] AudioDeviceRecoveryStats GetStats() const noexcept;

private:
    void Run() noexcept;
    mutable std::mutex m_statsMutex;
    std::mutex m_waitMutex;
    std::condition_variable m_waitCv;
    bool m_stop = true;
    std::thread m_thread;
    Probe m_probe;
    Recover m_recover;
    AudioDeviceRecoveryStats m_stats{};
};
}
