#include "GPlatform/FoundationHealth/HealthRegistry.hpp"

#include <cassert>
#include <stdexcept>

using namespace GPlatform::FoundationHealth;

int main() {
    HealthRegistry registry;
    assert(registry.Evaluate().state == HealthState::Unknown);
    assert(registry.Register({"storage", "Storage", true, [] { return HealthCheckResult{HealthState::Healthy, "ready"}; }}));
    assert(!registry.Register({"storage", "Storage", true, [] { return HealthCheckResult{}; }}));
    assert(registry.Register({"network", "Network", false, [] { return HealthCheckResult{HealthState::Degraded, "offline; local mode"}; }}));
    auto report = registry.Evaluate();
    assert(report.state == HealthState::Degraded);
    assert(report.healthy == 1 && report.degraded == 1 && report.checks.size() == 2);
    assert(report.registryRevision == 2);

    assert(registry.Register({"critical-unknown", "CriticalService", true, [] { return HealthCheckResult{HealthState::Unknown, "not probed"}; }}));
    assert(registry.Evaluate().state == HealthState::Unhealthy);
    assert(registry.Unregister("critical-unknown"));

    assert(registry.Register({"throws", "Plugin", false, []() -> HealthCheckResult { throw std::runtime_error("probe failed"); }}));
    report = registry.Evaluate();
    assert(report.state == HealthState::Unhealthy);
    assert(report.unhealthy == 1);

    // A callback may mutate the registry: Evaluate uses a stable snapshot and never holds its lock.
    assert(registry.Register({"self-remove", "Lifecycle", false, [&registry] {
        registry.Unregister("self-remove");
        return HealthCheckResult{HealthState::Healthy, {}};
    }}));
    report = registry.Evaluate();
    assert(report.checks.size() == 4);
    assert(!registry.Unregister("self-remove"));
    assert(registry.Unregister("throws"));
    assert(registry.Unregister("network"));
    assert(registry.Unregister("storage"));
    assert(registry.Evaluate().state == HealthState::Unknown);
}
