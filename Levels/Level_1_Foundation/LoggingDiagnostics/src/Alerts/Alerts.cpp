#include "GPlatform/Diagnostics/Alerts/Alerts.hpp"
#include <cmath>
#include <utility>

namespace GPlatform::Diagnostics {
bool AlertEngine::AddRule(AlertRule rule) {
    if (rule.id.empty() || rule.metric.empty() || !std::isfinite(rule.threshold) ||
        !std::isfinite(rule.resolveThreshold) || rule.consecutiveBreaches == 0 ||
        rule.cooldown.count() < 0) return false;
    std::lock_guard lock(mutex_);
    if (rules_.contains(rule.id)) return false;
    states_.emplace(rule.id, State{});
    rules_.emplace(rule.id, std::move(rule));
    return true;
}
bool AlertEngine::RemoveRule(const std::string& id) {
    std::lock_guard lock(mutex_);
    states_.erase(id);
    return rules_.erase(id) != 0;
}
bool AlertEngine::Breached(AlertComparison op, double value, double threshold) noexcept {
    switch (op) {
    case AlertComparison::Greater: return value > threshold;
    case AlertComparison::GreaterOrEqual: return value >= threshold;
    case AlertComparison::Less: return value < threshold;
    case AlertComparison::LessOrEqual: return value <= threshold;
    }
    return false;
}
bool AlertEngine::Resolved(AlertComparison op, double value, double threshold) noexcept {
    switch (op) {
    case AlertComparison::Greater: case AlertComparison::GreaterOrEqual: return value <= threshold;
    case AlertComparison::Less: case AlertComparison::LessOrEqual: return value >= threshold;
    }
    return true;
}
std::vector<AlertEvent> AlertEngine::Evaluate(const MetricSnapshot& metrics,
    std::chrono::system_clock::time_point now) {
    std::lock_guard lock(mutex_);
    std::vector<AlertEvent> events;
    for (const auto& [id, rule] : rules_) {
        const auto metric = metrics.values.find(rule.metric);
        if (metric == metrics.values.end() || !std::isfinite(metric->second)) continue;
        auto& state = states_[id];
        const bool breached = Breached(rule.comparison, metric->second, rule.threshold);
        if (!state.active) {
            state.breaches = breached ? state.breaches + 1 : 0;
            const bool cooldownPassed = state.lastEvent.time_since_epoch().count() == 0 ||
                now - state.lastEvent >= rule.cooldown;
            if (state.breaches >= rule.consecutiveBreaches && cooldownPassed) {
                state.active = true; state.breaches = 0; state.lastEvent = now;
                events.push_back({id, rule.metric, metric->second, rule.threshold, rule.severity, true, now});
            }
        } else if (Resolved(rule.comparison, metric->second, rule.resolveThreshold)) {
            state.active = false; state.breaches = 0; state.lastEvent = now;
            events.push_back({id, rule.metric, metric->second, rule.resolveThreshold, rule.severity, false, now});
        }
    }
    return events;
}
void AlertEngine::Reset() { std::lock_guard lock(mutex_); for (auto& [id, state] : states_) state = {}; }
}
