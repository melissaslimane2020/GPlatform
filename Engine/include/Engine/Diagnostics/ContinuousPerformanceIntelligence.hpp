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
    double regression_threshold{0.05};
    double noise_multiplier{3.0};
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
    Result<PerformanceAssessment> observe(const PerformanceObservation& observation);
    std::vector<PerformanceAssessment> snapshot() const;
    std::uint64_t dropped_history() const;
    std::string export_csv() const;
    void reset_observations();
};
}
