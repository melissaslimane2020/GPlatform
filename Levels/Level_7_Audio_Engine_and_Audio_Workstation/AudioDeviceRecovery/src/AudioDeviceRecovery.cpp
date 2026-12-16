#include "GPlatform/Audio/AudioDeviceRecovery.hpp"
#include <algorithm>
#include <utility>

namespace GPlatform::Audio {
AudioDeviceRecoveryMonitor::~AudioDeviceRecoveryMonitor() { Stop(); }

bool AudioDeviceRecoveryMonitor::Start(Probe probe, Recover recover) noexcept {
    if (!probe || !recover) return false;
    Stop();
    {
        std::scoped_lock lock(m_statsMutex);
        m_probe = std::move(probe);
        m_recover = std::move(recover);
        m_stats = {};
        m_stats.monitoring = true;
    }
    {
        std::scoped_lock lock(m_waitMutex);
        m_stop = false;
    }
    try {
        m_thread = std::thread([this] { Run(); });
    } catch (...) {
        std::scoped_lock lock(m_statsMutex);
        m_stats.monitoring = false;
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

void AudioDeviceRecoveryMonitor::Run() noexcept {
    auto retryDelay = std::chrono::milliseconds(250);
    for (;;) {
        {
            std::unique_lock lock(m_waitMutex);
            m_waitCv.wait_for(lock, retryDelay, [this] { return m_stop; });
            if (m_stop) break;
        }
        Probe probe;
        Recover recover;
        {
            std::scoped_lock lock(m_statsMutex);
            probe = m_probe;
            recover = m_recover;
        }
        if (!probe || !recover) break;
        AudioDeviceProbeResult state = AudioDeviceProbeResult::Unavailable;
        try { state = probe(); } catch (...) { state = AudioDeviceProbeResult::Unavailable; }
        {
            std::scoped_lock lock(m_statsMutex);
            ++m_stats.detectionPasses;
            m_stats.deviceStarted = state == AudioDeviceProbeResult::Started;
        }
        if (state != AudioDeviceProbeResult::Stopped) {
            retryDelay = std::chrono::milliseconds(250);
            continue;
        }
        {
            std::scoped_lock lock(m_statsMutex);
            ++m_stats.recoveryAttempts;
        }
        std::string error;
        try { error = recover(); } catch (...) { error = "Audio device recovery callback threw an exception."; }
        {
            std::scoped_lock lock(m_statsMutex);
            if (error.empty()) {
                ++m_stats.successfulRecoveries;
                m_stats.deviceStarted = true;
            } else {
                ++m_stats.failedRecoveries;
                m_stats.deviceStarted = false;
            }
        }
        retryDelay = error.empty() ? std::chrono::milliseconds(250)
            : std::min(retryDelay * 2, std::chrono::milliseconds(5000));
    }
}
}
