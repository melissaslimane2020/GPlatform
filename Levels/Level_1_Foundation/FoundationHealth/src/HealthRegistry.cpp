#include "GPlatform/FoundationHealth/HealthRegistry.hpp"

#include <algorithm>
#include <exception>
#include <utility>

namespace GPlatform::FoundationHealth {
namespace {
HealthState Combine(HealthState current, HealthState next, bool critical) {
    if (next == HealthState::Unknown) return critical ? HealthState::Unhealthy : (current == HealthState::Unhealthy ? current : HealthState::Unknown);
    if (next == HealthState::Unhealthy) return HealthState::Unhealthy;
    if (next == HealthState::Degraded && current != HealthState::Unhealthy) return HealthState::Degraded;
    if (current == HealthState::Unknown) return HealthState::Unknown;
    (void)critical;
    return current;
}
}

bool HealthRegistry::Register(HealthCheck check) {
    if (check.id.empty() || check.component.empty() || !check.run) return false;
    std::lock_guard lock(mutex_);
    if (std::any_of(checks_.begin(), checks_.end(), [&](const auto& item) { return item.id == check.id; })) return false;
    checks_.push_back(std::move(check));
    ++revision_;
    return true;
}

bool HealthRegistry::Unregister(const std::string& id) {
    std::lock_guard lock(mutex_);
    const auto oldSize = checks_.size();
    std::erase_if(checks_, [&](const auto& item) { return item.id == id; });
    if (checks_.size() == oldSize) return false;
    ++revision_;
    return true;
}

HealthReport HealthRegistry::Evaluate() const {
    std::vector<HealthCheck> snapshot;
    HealthReport report;
    {
        std::lock_guard lock(mutex_);
        snapshot = checks_;
        report.registryRevision = revision_;
    }
    report.evaluatedAt = std::chrono::system_clock::now();
    report.state = snapshot.empty() ? HealthState::Unknown : HealthState::Healthy;

    // Callbacks execute outside the registry lock: checks may register/unregister checks.
    for (const auto& check : snapshot) {
        const auto start = std::chrono::steady_clock::now();
        HealthCheckResult result;
        try {
            result = check.run();
        } catch (const std::exception& error) {
            result = {HealthState::Unhealthy, error.what()};
        } catch (...) {
            result = {HealthState::Unhealthy, "health check threw a non-standard exception"};
        }
        const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - start);
        report.checks.push_back({check.id, check.component, result.state, check.critical, elapsed, std::move(result.message)});
        switch (result.state) {
            case HealthState::Healthy: ++report.healthy; break;
            case HealthState::Degraded: ++report.degraded; break;
            case HealthState::Unhealthy: ++report.unhealthy; break;
            case HealthState::Unknown: ++report.unknown; break;
        }
        report.state = Combine(report.state, result.state, check.critical);
    }
    return report;
}

std::uint64_t HealthRegistry::Revision() const {
    std::lock_guard lock(mutex_);
    return revision_;
}
} // namespace GPlatform::FoundationHealth
