#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace GPlatform::FoundationHealth {

enum class HealthState : std::uint8_t { Healthy, Degraded, Unhealthy, Unknown };

struct HealthCheckResult {
    HealthState state{HealthState::Healthy};
    std::string message;
};

struct HealthCheck {
    std::string id;
    std::string component;
    bool critical{false};
    std::function<HealthCheckResult()> run;
};

struct HealthCheckReport {
    std::string id;
    std::string component;
    HealthState state{HealthState::Unknown};
    bool critical{false};
    std::chrono::microseconds duration{0};
    std::string message;
};

struct HealthReport {
    HealthState state{HealthState::Unknown};
    std::uint64_t registryRevision{0};
    std::chrono::system_clock::time_point evaluatedAt{};
    std::vector<HealthCheckReport> checks;
    std::size_t healthy{0};
    std::size_t degraded{0};
    std::size_t unhealthy{0};
    std::size_t unknown{0};
};

class HealthRegistry final {
public:
    // Registration is idempotent only for the same identifier: duplicates are rejected.
    bool Register(HealthCheck check);
    bool Unregister(const std::string& id);
    HealthReport Evaluate() const;
    std::uint64_t Revision() const;

private:
    mutable std::mutex mutex_;
    std::vector<HealthCheck> checks_;
    std::uint64_t revision_{0};
};

} // namespace GPlatform::FoundationHealth
