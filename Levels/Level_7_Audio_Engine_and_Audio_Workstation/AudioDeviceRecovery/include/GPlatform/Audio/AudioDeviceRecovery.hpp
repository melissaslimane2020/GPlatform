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

enum class AudioDeviceProbeResult : std::uint8_t { Unavailable, Started, Stopped, Interrupted };
enum class AudioDeviceRecoveryState : std::uint8_t {
    Idle,
    Monitoring,
    DeviceUnavailable,
    DeviceInterrupted,
    Recovering,
    WaitingToRetry,
    Recovered,
    Failed,
    Cancelled
};

// Retry timing is owned by the monitor thread. Delays are bounded and every
// wait is interruptible by Stop(); no retry work is run by the audio callback.
struct AudioDeviceRecoveryPolicy {
    std::chrono::milliseconds initialRetryDelay{250};
    std::chrono::milliseconds maximumRetryDelay{5000};
    std::chrono::milliseconds healthyProbeInterval{250};
    std::uint32_t backoffMultiplier = 2;
};

struct AudioDeviceRecoveryStats {
    std::uint64_t detectionPasses = 0;
    std::uint64_t recoveryAttempts = 0;
    std::uint64_t successfulRecoveries = 0;
    std::uint64_t failedRecoveries = 0;
    std::uint64_t consecutiveFailures = 0;
    AudioDeviceRecoveryState state = AudioDeviceRecoveryState::Idle;
    AudioDeviceProbeResult lastProbeResult = AudioDeviceProbeResult::Unavailable;
    std::chrono::milliseconds pendingRetryDelay{0};
    std::string lastError;
    bool retryPending = false;
    bool monitoring = false;
    bool deviceStarted = false;
};

struct AudioInterruptionStats {
    std::uint64_t interruptionsStarted = 0;
    std::uint64_t interruptionsEnded = 0;
    std::uint32_t activeReasons = 0;
    bool interrupted = false;
};

// Control-plane transitions only. Never call this controller from the
// real-time audio callback because transitions may serialize and block.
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

// Owns device-loss monitoring, bounded exponential retry and recovery telemetry.
// Probe and Recover execute only on the dedicated monitor thread. They must
// serialize native-backend access through the owning engine and must not be
// wired to the real-time callback.
class AudioDeviceRecoveryMonitor final {
public:
    using Probe = std::function<AudioDeviceProbeResult()>;
    using Recover = std::function<std::string()>;

    AudioDeviceRecoveryMonitor() = default;
    ~AudioDeviceRecoveryMonitor();
    AudioDeviceRecoveryMonitor(const AudioDeviceRecoveryMonitor&) = delete;
    AudioDeviceRecoveryMonitor& operator=(const AudioDeviceRecoveryMonitor&) = delete;

    [[nodiscard]] bool Start(Probe probe, Recover recover,
        AudioDeviceRecoveryPolicy policy = {}) noexcept;
    void Stop() noexcept;
    void Reset() noexcept;
    [[nodiscard]] AudioDeviceRecoveryStats GetStats() const noexcept;

private:
    void Run() noexcept;
    [[nodiscard]] bool WaitFor(std::chrono::milliseconds duration) noexcept;
    mutable std::mutex m_statsMutex;
    std::mutex m_waitMutex;
    std::condition_variable m_waitCv;
    bool m_stop = true;
    std::thread m_thread;
    Probe m_probe;
    Recover m_recover;
    AudioDeviceRecoveryPolicy m_policy{};
    AudioDeviceRecoveryStats m_stats{};
};
}
