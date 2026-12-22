#include "GPlatform/Audio/AudioDeviceRecovery.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <string>
#include <thread>

namespace {
template <typename Predicate>
bool WaitUntil(Predicate predicate, std::chrono::milliseconds timeout = std::chrono::milliseconds{1500}) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        if (predicate()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds{2});
    }
    return predicate();
}
}

int main() {
    using namespace GPlatform::Audio;
    using namespace std::chrono_literals;

    AudioDeviceRecoveryMonitor monitor;
    monitor.Reset();
    const auto empty = monitor.GetStats();
    assert(!empty.monitoring);
    assert(empty.recoveryAttempts == 0);
    assert(empty.state == AudioDeviceRecoveryState::Idle);
    assert(!monitor.Start({}, {}));

    AudioDeviceRecoveryPolicy invalidPolicy;
    invalidPolicy.initialRetryDelay = 0ms;
    assert(!monitor.Start([] { return AudioDeviceProbeResult::Stopped; },
        [] { return std::string{"failure"}; }, invalidPolicy));

    // Failed attempts use a visible 40 -> 80 -> 80 ms bounded exponential
    // schedule. Stop must interrupt the pending wait without another attempt.
    AudioDeviceRecoveryPolicy policy;
    policy.initialRetryDelay = 40ms;
    policy.maximumRetryDelay = 80ms;
    policy.healthyProbeInterval = 10ms;
    policy.backoffMultiplier = 2;

    const auto callerThread = std::this_thread::get_id();
    std::atomic<bool> callbackRanOnCaller{false};
    std::atomic<unsigned> probes{0};
    std::atomic<unsigned> recoveries{0};
    assert(monitor.Start(
        [&] {
            if (std::this_thread::get_id() == callerThread) callbackRanOnCaller.store(true);
            ++probes;
            return AudioDeviceProbeResult::Stopped;
        },
        [&] { ++recoveries; return std::string{"device open failed"}; },
        policy));

    assert(WaitUntil([&] {
        const auto stats = monitor.GetStats();
        return stats.state == AudioDeviceRecoveryState::WaitingToRetry &&
            stats.recoveryAttempts == 1 && stats.retryPending;
    }));
    auto stats = monitor.GetStats();
    assert(!callbackRanOnCaller.load()); // Probe is never dispatched synchronously by Start.
    assert(stats.pendingRetryDelay == 40ms);
    assert(stats.lastProbeResult == AudioDeviceProbeResult::Stopped);
    assert(stats.lastError == "device open failed");
    assert(stats.consecutiveFailures == 1);

    assert(WaitUntil([&] {
        const auto current = monitor.GetStats();
        return current.recoveryAttempts >= 2 &&
            current.state == AudioDeviceRecoveryState::WaitingToRetry;
    }));
    stats = monitor.GetStats();
    assert(stats.pendingRetryDelay == 80ms);
    assert(stats.consecutiveFailures == 2);

    assert(WaitUntil([&] {
        const auto current = monitor.GetStats();
        return current.recoveryAttempts >= 3 &&
            current.state == AudioDeviceRecoveryState::WaitingToRetry;
    }));
    stats = monitor.GetStats();
    assert(stats.pendingRetryDelay == 80ms); // capped, never grows without bound
    assert(stats.consecutiveFailures == 3);
    const auto attemptsBeforeStop = recoveries.load();

    const auto stopStarted = std::chrono::steady_clock::now();
    monitor.Stop();
    const auto stopDuration = std::chrono::steady_clock::now() - stopStarted;
    assert(stopDuration < 50ms);
    stats = monitor.GetStats();
    assert(!stats.monitoring);
    assert(!stats.retryPending);
    assert(stats.pendingRetryDelay == 0ms);
    assert(stats.state == AudioDeviceRecoveryState::Cancelled);
    std::this_thread::sleep_for(100ms);
    assert(recoveries.load() == attemptsBeforeStop);

    // A successful recovery is observable and clears the previous failure.
    AudioDeviceRecoveryMonitor successfulMonitor;
    auto successPolicy = policy;
    successPolicy.healthyProbeInterval = 500ms; // Keep Recovered observable for the assertion.
    std::atomic<unsigned> successAttempts{0};
    assert(successfulMonitor.Start(
        [] { return AudioDeviceProbeResult::Stopped; },
        [&] {
            return ++successAttempts == 1 ? std::string{"transient failure"} : std::string{};
        }, successPolicy));
    assert(WaitUntil([&] {
        const auto current = successfulMonitor.GetStats();
        return current.successfulRecoveries == 1 &&
            current.state == AudioDeviceRecoveryState::Recovered;
    }));
    const auto recovered = successfulMonitor.GetStats();
    assert(recovered.lastError.empty());
    assert(recovered.consecutiveFailures == 0);
    successfulMonitor.Stop();

    // Unavailable and intentionally interrupted endpoints are polled, not
    // repeatedly reopened. Recovery starts only after a Stopped probe.
    const AudioDeviceProbeResult passiveProbeResults[] = {
        AudioDeviceProbeResult::Unavailable, AudioDeviceProbeResult::Interrupted};
    for (const auto probeResult : passiveProbeResults) {
        AudioDeviceRecoveryMonitor passiveMonitor;
        auto passivePolicy = policy;
        passivePolicy.healthyProbeInterval = 10ms;
        std::atomic<unsigned> passiveRecoveries{0};
        assert(passiveMonitor.Start(
            [probeResult] { return probeResult; },
            [&] { ++passiveRecoveries; return std::string{}; }, passivePolicy));
        assert(WaitUntil([&] {
            const auto current = passiveMonitor.GetStats();
            const auto expected = probeResult == AudioDeviceProbeResult::Unavailable
                ? AudioDeviceRecoveryState::DeviceUnavailable
                : AudioDeviceRecoveryState::DeviceInterrupted;
            return current.state == expected && current.detectionPasses >= 1;
        }));
        const auto passiveStats = passiveMonitor.GetStats();
        assert(passiveStats.recoveryAttempts == 0);
        assert(!passiveStats.retryPending);
        assert(passiveRecoveries.load() == 0);
        passiveMonitor.Stop();
        assert(passiveMonitor.GetStats().state == AudioDeviceRecoveryState::Cancelled);
    }

    // Shutdown must join an in-flight recovery callback before its captured
    // state can be destroyed. Hold recovery deliberately, race Stop from another
    // thread, and prove Stop cannot return until the callback has quiesced.
    AudioDeviceRecoveryMonitor inFlightMonitor;
    auto inFlightPolicy = policy;
    inFlightPolicy.initialRetryDelay = 1ms;
    inFlightPolicy.maximumRetryDelay = 1ms;
    inFlightPolicy.healthyProbeInterval = 1s;
    std::atomic<bool> recoveryEntered{false};
    std::atomic<bool> allowRecoveryExit{false};
    std::atomic<bool> recoveryCompleted{false};
    std::atomic<bool> stopReturned{false};
    assert(inFlightMonitor.Start(
        [] { return AudioDeviceProbeResult::Stopped; },
        [&] {
            recoveryEntered.store(true, std::memory_order_release);
            while (!allowRecoveryExit.load(std::memory_order_acquire))
                std::this_thread::yield();
            recoveryCompleted.store(true, std::memory_order_release);
            return std::string{};
        }, inFlightPolicy));
    assert(WaitUntil([&] { return recoveryEntered.load(std::memory_order_acquire); }));
    std::thread concurrentStop([&] {
        inFlightMonitor.Stop();
        stopReturned.store(true, std::memory_order_release);
    });
    std::this_thread::sleep_for(5ms);
    assert(!stopReturned.load(std::memory_order_acquire));
    allowRecoveryExit.store(true, std::memory_order_release);
    concurrentStop.join();
    assert(recoveryCompleted.load(std::memory_order_acquire));
    assert(stopReturned.load(std::memory_order_acquire));
    const auto stoppedInFlight = inFlightMonitor.GetStats();
    assert(!stoppedInFlight.monitoring);
    assert(stoppedInFlight.state == AudioDeviceRecoveryState::Cancelled);

    AudioInterruptionController interruptions;
    assert(!interruptions.IsInterrupted());
    unsigned transitions = 0;
    const auto transition = [&transitions](bool) { ++transitions; return true; };
    assert(interruptions.SetActive(AudioInterruptionReason::ApplicationFocusLost, true, transition));
    assert(interruptions.IsInterrupted());
    assert(interruptions.SetActive(AudioInterruptionReason::SystemSuspended, true, transition));
    assert(transitions == 1);
    auto interruptionStats = interruptions.GetStats();
    assert(interruptionStats.interruptionsStarted == 1 && interruptionStats.activeReasons == 3);
    assert(interruptions.SetActive(AudioInterruptionReason::ApplicationFocusLost, false, transition));
    assert(interruptions.IsInterrupted());
    assert(interruptions.SetActive(AudioInterruptionReason::SystemSuspended, false, transition));
    assert(!interruptions.IsInterrupted());
    interruptionStats = interruptions.GetStats();
    assert(interruptionStats.interruptionsEnded == 1 && interruptionStats.activeReasons == 0);
    assert(transitions == 2);
    assert(!interruptions.SetActive(static_cast<AudioInterruptionReason>(4), true, transition));
    return 0;
}
