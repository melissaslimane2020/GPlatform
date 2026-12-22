#include "GPlatform/Audio/AudioDeviceRecovery.hpp"
#include <algorithm>
#include <utility>

namespace GPlatform::Audio {
namespace {
bool IsValidPolicy(const AudioDeviceRecoveryPolicy& policy) noexcept {
    return policy.initialRetryDelay.count() > 0 &&
        policy.maximumRetryDelay >= policy.initialRetryDelay &&
        policy.healthyProbeInterval.count() > 0 &&
        policy.backoffMultiplier >= 2;
}

std::chrono::milliseconds NextRetryDelay(std::chrono::milliseconds current,
    const AudioDeviceRecoveryPolicy& policy) noexcept {
    const auto maximum = policy.maximumRetryDelay.count();
    const auto value = current.count();
    const auto multiplier = static_cast<std::int64_t>(policy.backoffMultiplier);
    if (value >= maximum || value > maximum / multiplier) return policy.maximumRetryDelay;
    return std::chrono::milliseconds(std::min(value * multiplier, maximum));
}
}

bool AudioInterruptionController::SetActive(AudioInterruptionReason reason, bool active,
    Transition transition) noexcept {
    const auto bit = static_cast<std::uint8_t>(reason);
    constexpr std::uint32_t allowed =
        static_cast<std::uint8_t>(AudioInterruptionReason::ApplicationFocusLost) |
        static_cast<std::uint8_t>(AudioInterruptionReason::SystemSuspended);
    if (bit == 0 || (bit & (bit - 1u)) != 0 || (bit & ~allowed) != 0) return false;
    std::scoped_lock serial(m_transitionMutex);
    std::uint32_t previous = 0;
    {
        std::scoped_lock lock(m_mutex);
        previous = m_stats.activeReasons;
    }
    const std::uint32_t next = active ? (previous | bit) : (previous & ~bit);
    if (next == previous) return true;
    const bool wasInterrupted = previous != 0;
    const bool interrupted = next != 0;
    if (wasInterrupted != interrupted) {
        if (!transition) return false;
        bool transitioned = false;
        try { transitioned = transition(interrupted); } catch (...) { transitioned = false; }
        if (!transitioned) return false;
    }
    {
        std::scoped_lock lock(m_mutex);
        m_stats.activeReasons = next;
        m_stats.interrupted = interrupted;
        if (!wasInterrupted && interrupted) ++m_stats.interruptionsStarted;
        if (wasInterrupted && !interrupted) ++m_stats.interruptionsEnded;
    }
    return true;
}

AudioInterruptionStats AudioInterruptionController::GetStats() const noexcept {
    std::scoped_lock lock(m_mutex);
    return m_stats;
}

bool AudioInterruptionController::IsInterrupted() const noexcept {
    std::scoped_lock lock(m_mutex);
    return m_stats.interrupted;
}

void AudioInterruptionController::Reset() noexcept {
    std::scoped_lock serial(m_transitionMutex);
    std::scoped_lock lock(m_mutex);
    m_stats = {};
}

AudioDeviceRecoveryMonitor::~AudioDeviceRecoveryMonitor() { Stop(); }

bool AudioDeviceRecoveryMonitor::Start(Probe probe, Recover recover,
    AudioDeviceRecoveryPolicy policy) noexcept {
    if (!probe || !recover || !IsValidPolicy(policy)) return false;
    Stop();
    {
        std::scoped_lock lock(m_statsMutex);
        m_probe = std::move(probe);
        m_recover = std::move(recover);
        m_policy = policy;
        m_stats = {};
        m_stats.monitoring = true;
        m_stats.state = AudioDeviceRecoveryState::Monitoring;
    }
    {
        std::scoped_lock lock(m_waitMutex);
        m_stop = false;
    }
    try {
        // The first probe is dispatched asynchronously. Start never performs
        // device discovery or recovery on its caller (especially not audio RT).
        m_thread = std::thread([this] { Run(); });
    } catch (...) {
        std::scoped_lock lock(m_statsMutex);
        m_stats.monitoring = false;
        m_stats.state = AudioDeviceRecoveryState::Failed;
        std::scoped_lock waitLock(m_waitMutex);
        m_stop = true;
        m_probe = {};
        m_recover = {};
        return false;
    }
    return true;
}

void AudioDeviceRecoveryMonitor::Stop() noexcept {
    {
        std::scoped_lock lock(m_waitMutex);
        m_stop = true;
    }
    m_waitCv.notify_all();
    if (m_thread.joinable()) m_thread.join();
    std::scoped_lock lock(m_statsMutex);
    m_stats.monitoring = false;
    m_stats.retryPending = false;
    m_stats.pendingRetryDelay = std::chrono::milliseconds{0};
    if (m_stats.state != AudioDeviceRecoveryState::Idle)
        m_stats.state = AudioDeviceRecoveryState::Cancelled;
    m_stats.deviceStarted = false;
    m_probe = {};
    m_recover = {};
}

void AudioDeviceRecoveryMonitor::Reset() noexcept {
    Stop();
    std::scoped_lock lock(m_statsMutex);
    m_stats = {};
}

AudioDeviceRecoveryStats AudioDeviceRecoveryMonitor::GetStats() const noexcept {
    std::scoped_lock lock(m_statsMutex);
    return m_stats;
}

bool AudioDeviceRecoveryMonitor::WaitFor(std::chrono::milliseconds duration) noexcept {
    std::unique_lock lock(m_waitMutex);
    return m_waitCv.wait_for(lock, duration, [this] { return m_stop; });
}

void AudioDeviceRecoveryMonitor::Run() noexcept {
    auto retryDelay = m_policy.initialRetryDelay;
    for (;;) {
        if (WaitFor(std::chrono::milliseconds{0})) break;

        Probe probe;
        Recover recover;
        {
            std::scoped_lock lock(m_statsMutex);
            probe = m_probe;
            recover = m_recover;
        }
        if (!probe || !recover) break;

        AudioDeviceProbeResult probeResult = AudioDeviceProbeResult::Unavailable;
        try { probeResult = probe(); } catch (...) { probeResult = AudioDeviceProbeResult::Unavailable; }

        {
            std::scoped_lock lock(m_statsMutex);
            ++m_stats.detectionPasses;
            m_stats.lastProbeResult = probeResult;
            m_stats.deviceStarted = probeResult == AudioDeviceProbeResult::Started;
            if (probeResult != AudioDeviceProbeResult::Stopped) {
                // No retry is currently scheduled while the device is healthy,
                // unavailable, or intentionally interrupted. Keep the last
                // failure count for diagnosis unless health is confirmed.
                m_stats.retryPending = false;
                m_stats.pendingRetryDelay = std::chrono::milliseconds{0};
            }
            if (probeResult == AudioDeviceProbeResult::Unavailable)
                m_stats.state = AudioDeviceRecoveryState::DeviceUnavailable;
            else if (probeResult == AudioDeviceProbeResult::Interrupted)
                m_stats.state = AudioDeviceRecoveryState::DeviceInterrupted;
            else if (probeResult == AudioDeviceProbeResult::Started) {
                m_stats.state = AudioDeviceRecoveryState::Monitoring;
                m_stats.consecutiveFailures = 0;
                retryDelay = m_policy.initialRetryDelay;
            }
        }

        if (probeResult == AudioDeviceProbeResult::Stopped) {
            {
                std::scoped_lock lock(m_statsMutex);
                m_stats.state = AudioDeviceRecoveryState::Recovering;
                m_stats.retryPending = false;
                m_stats.pendingRetryDelay = std::chrono::milliseconds{0};
                ++m_stats.recoveryAttempts;
            }

            std::string error;
            try { error = recover(); }
            catch (...) { error = "Audio device recovery callback threw an exception."; }

            if (WaitFor(std::chrono::milliseconds{0})) break;
            if (error.empty()) {
                {
                    std::scoped_lock lock(m_statsMutex);
                    ++m_stats.successfulRecoveries;
                    m_stats.consecutiveFailures = 0;
                    m_stats.deviceStarted = true;
                    m_stats.state = AudioDeviceRecoveryState::Recovered;
                    m_stats.lastError.clear();
                    m_stats.retryPending = false;
                    m_stats.pendingRetryDelay = std::chrono::milliseconds{0};
                }
                retryDelay = m_policy.initialRetryDelay;
                if (WaitFor(m_policy.healthyProbeInterval)) break;
                continue;
            }

            {
                std::scoped_lock lock(m_statsMutex);
                ++m_stats.failedRecoveries;
                ++m_stats.consecutiveFailures;
                m_stats.deviceStarted = false;
                m_stats.state = AudioDeviceRecoveryState::WaitingToRetry;
                m_stats.lastError = error;
                m_stats.retryPending = true;
                m_stats.pendingRetryDelay = retryDelay;
            }
            if (WaitFor(retryDelay)) break;
            retryDelay = NextRetryDelay(retryDelay, m_policy);
            continue;
        }

        // A healthy or unavailable/interrupted probe is polled at a fixed,
        // bounded cadence. No busy loop is possible, and Stop wakes this wait.
        if (WaitFor(m_policy.healthyProbeInterval)) break;
    }

    std::scoped_lock lock(m_statsMutex);
    m_stats.monitoring = false;
    m_stats.retryPending = false;
    m_stats.pendingRetryDelay = std::chrono::milliseconds{0};
    if (m_stats.state != AudioDeviceRecoveryState::Failed)
        m_stats.state = AudioDeviceRecoveryState::Cancelled;
}
}
