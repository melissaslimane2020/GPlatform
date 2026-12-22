#pragma once
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <stop_token>
#include <string>
#include <vector>
namespace GPlatform::FoundationHealth {
enum class HealthState : std::uint8_t { Healthy, Degraded, Unhealthy, Unknown };
struct HealthCheckResult { HealthState state{HealthState::Healthy}; std::string message; };
struct HealthCheck {
 std::string id; std::string component; bool critical{false};
 std::function<HealthCheckResult()> run;
 std::chrono::milliseconds timeout{2000};
 std::function<HealthCheckResult(std::stop_token)> runCancellable;
};
struct HealthCheckReport {
 std::string id; std::string component; HealthState state{HealthState::Unknown}; bool critical{false};
 std::chrono::microseconds duration{0}; std::string message; bool timedOut{false}; bool cancelled{false};
};
struct HealthReport {
 HealthState state{HealthState::Unknown}; std::uint64_t registryRevision{0};
 std::chrono::system_clock::time_point evaluatedAt{}; std::vector<HealthCheckReport> checks;
 std::size_t healthy{0},degraded{0},unhealthy{0},unknown{0}; bool cancelled{false};
};
HealthCheck MakeFilesystemHealthCheck(
    std::string id,
    std::string component,
    std::filesystem::path directory,
    std::uintmax_t minimumAvailableBytes,
    std::chrono::milliseconds timeout = std::chrono::milliseconds{2000},
    bool critical = true);

class HealthRegistry final {
public:
 bool Register(HealthCheck check);
 bool Unregister(const std::string& id);
 HealthReport Evaluate(std::stop_token cancellation = {}) const;
 std::uint64_t Revision() const;
private:
 mutable std::mutex mutex_; std::vector<HealthCheck> checks_; std::uint64_t revision_{0};
};
} // namespace GPlatform::FoundationHealth
