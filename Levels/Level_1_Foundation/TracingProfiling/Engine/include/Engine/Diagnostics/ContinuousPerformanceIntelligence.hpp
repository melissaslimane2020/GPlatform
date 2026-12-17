#pragma once
#include "Engine/Core/Error.hpp"
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace Engine {
enum class PerformanceDirection { HigherIsWorse, LowerIsWorse };
enum class PerformanceStatus { InsufficientData, Healthy, Regression };
struct PerformancePolicy {
    std::size_t minimum_current_samples{5};
    std::size_t current_window_capacity{31};
    std::size_t history_capacity{4096};
    std::size_t maximum_baselines{1024};
    double regression_threshold{0.05};
    double noise_multiplier{3.0};
};
struct EnvironmentFingerprint {
    std::string platform, architecture, build_type, compiler, compiler_version;
    std::string workload, configuration, cpu_model, gpu_model, driver_version;
    [[nodiscard]] bool IsComplete() const noexcept {
        return !platform.empty() && !architecture.empty() && !build_type.empty() &&
            !compiler.empty() && !compiler_version.empty() && !workload.empty() &&
            !configuration.empty() && platform.size() <= 128 && architecture.size() <= 128 &&
            build_type.size() <= 128 && compiler.size() <= 128 && compiler_version.size() <= 128 &&
            workload.size() <= 128 && configuration.size() <= 128 && cpu_model.size() <= 128 &&
            gpu_model.size() <= 128 && driver_version.size() <= 128 &&
            platform.size() + architecture.size() + build_type.size() + compiler.size() +
            compiler_version.size() + workload.size() + configuration.size() + cpu_model.size() +
            gpu_model.size() + driver_version.size() + 40 <= 1024;
    }
    [[nodiscard]] std::string CanonicalKey() const {
        std::string key;
        const auto append = [&key](const std::string& value) {
            key += std::to_string(value.size()); key.push_back(':'); key += value; key.push_back('|');
        };
        append(platform); append(architecture); append(build_type); append(compiler);
        append(compiler_version); append(workload); append(configuration);
        append(cpu_model); append(gpu_model); append(driver_version);
        return key;
    }
};
struct PerformanceAssessment {
    std::string metric;
    std::string environment;
    PerformanceStatus status{PerformanceStatus::InsufficientData};
    double baseline_median{};
    double current_median{};
    double baseline_mad{};
    double change_ratio{};
    std::size_t current_samples{};
    std::uint64_t timestamp_ns{};
};
struct PerformanceObservation {
    std::string metric;
    std::string environment;
    double value{};
    std::uint64_t timestamp_ns{};
};
class ContinuousPerformanceIntelligence {
    struct Baseline { double median{}, mad{}; PerformanceDirection direction{}; std::size_t samples{}; };
    struct Key { std::string metric, environment; bool operator<(const Key& o) const noexcept { return metric<o.metric || (metric==o.metric && environment<o.environment); } };
    mutable std::mutex mutex_;
    PerformancePolicy policy_;
    std::map<Key,Baseline> baselines_;
    std::map<Key,std::vector<double>> windows_;
    std::vector<PerformanceAssessment> history_;
    std::uint64_t dropped_history_{};
    static double median(std::vector<double>);
    static std::uint64_t now_ns() noexcept;
public:
    explicit ContinuousPerformanceIntelligence(PerformancePolicy policy = {});
    Result<void> establish_baseline(std::string_view metric, std::string_view environment,
        const std::vector<double>& samples, PerformanceDirection direction);
    Result<void> establish_baseline(std::string_view metric, const EnvironmentFingerprint& environment,
        const std::vector<double>& samples, PerformanceDirection direction) {
        if (!environment.IsComplete())
            return Result<void>::failure(ErrorCode::InvalidArgument, "Environment fingerprint is incomplete");
        return establish_baseline(metric, environment.CanonicalKey(), samples, direction);
    }
    Result<PerformanceAssessment> observe(const PerformanceObservation& observation);
    Result<PerformanceAssessment> observe(const PerformanceObservation& observation,
        const EnvironmentFingerprint& environment) {
        if (!environment.IsComplete())
            return Result<PerformanceAssessment>::failure(ErrorCode::InvalidArgument, "Environment fingerprint is incomplete");
        auto matched = observation;
        matched.environment = environment.CanonicalKey();
        return observe(matched);
    }
    std::vector<PerformanceAssessment> snapshot() const;
    std::uint64_t dropped_history() const;
    std::string export_csv() const;
    void reset_observations();
};
}
