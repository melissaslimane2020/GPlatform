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
    return 0;
}
