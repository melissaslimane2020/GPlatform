#pragma once
#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"
#include "GPlatform/Diagnostics/Export.hpp"
#include <chrono>
#include <cstddef>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace GPlatform::Diagnostics {
enum class AlertComparison { Greater, GreaterOrEqual, Less, LessOrEqual };
struct AlertRule {
    std::string id;
    std::string metric;
    AlertComparison comparison{AlertComparison::Greater};
    double threshold{};
    double resolveThreshold{};
    std::size_t consecutiveBreaches{1};
    std::chrono::milliseconds cooldown{0};
    DiagnosticSeverity severity{DiagnosticSeverity::Warning};
};
struct AlertEvent {
    std::string ruleId, metric;
    double observed{}, threshold{};
    DiagnosticSeverity severity{DiagnosticSeverity::Warning};
    bool active{};
    std::chrono::system_clock::time_point timestamp{};
};
class GPLATFORM_DIAGNOSTICS_API AlertEngine {
public:
    bool AddRule(AlertRule rule);
    bool RemoveRule(const std::string& id);
    std::vector<AlertEvent> Evaluate(const MetricSnapshot& metrics,
        std::chrono::system_clock::time_point now = std::chrono::system_clock::now());
    void Reset();
private:
    struct State { std::size_t breaches{}; bool active{}; std::chrono::system_clock::time_point lastEvent{}; };
    static bool Breached(AlertComparison, double, double) noexcept;
    static bool Resolved(AlertComparison, double, double) noexcept;
    mutable std::mutex mutex_;
    std::unordered_map<std::string, AlertRule> rules_;
    std::unordered_map<std::string, State> states_;
};
}
