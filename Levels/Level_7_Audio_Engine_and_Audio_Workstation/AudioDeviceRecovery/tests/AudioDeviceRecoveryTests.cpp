#include "GPlatform/Audio/AudioDeviceRecovery.hpp"
#include <cassert>
#include <string>

int main() {
    using namespace GPlatform::Audio;
    AudioDeviceRecoveryMonitor monitor;
    monitor.Reset();
    const auto empty = monitor.GetStats();
    assert(!empty.monitoring);
    assert(empty.recoveryAttempts == 0);
    assert(!monitor.Start({}, {}));
    monitor.Stop();
    assert(!monitor.GetStats().monitoring);

    AudioInterruptionController interruptions;
    assert(!interruptions.IsInterrupted());
    unsigned transitions = 0;
    const auto transition = [&transitions](bool) { ++transitions; return true; };
    assert(interruptions.SetActive(AudioInterruptionReason::ApplicationFocusLost, true, transition));
    assert(interruptions.IsInterrupted());
    assert(interruptions.SetActive(AudioInterruptionReason::SystemSuspended, true, transition));
    assert(transitions == 1);
    auto stats = interruptions.GetStats();
    assert(stats.interruptionsStarted == 1 && stats.activeReasons == 3);
    assert(interruptions.SetActive(AudioInterruptionReason::ApplicationFocusLost, false, transition));
    assert(interruptions.IsInterrupted());
    assert(interruptions.SetActive(AudioInterruptionReason::SystemSuspended, false, transition));
    assert(!interruptions.IsInterrupted());
    stats = interruptions.GetStats();
    assert(stats.interruptionsEnded == 1 && stats.activeReasons == 0);
    assert(transitions == 2);
    assert(!interruptions.SetActive(static_cast<AudioInterruptionReason>(4), true, transition));
    return 0;
}
