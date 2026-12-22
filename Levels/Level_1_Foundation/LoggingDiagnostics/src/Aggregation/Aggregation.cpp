#include "GPlatform/Diagnostics/Aggregation/Aggregation.hpp"
#include <algorithm>
#include <cmath>

namespace GPlatform::Diagnostics {
RollingAggregator::RollingAggregator(std::size_t sampleCapacity)
    : capacity_(std::max<std::size_t>(1, sampleCapacity)) {}
bool RollingAggregator::Observe(const std::string& name, double value) {
    if (name.empty() || name.size() > 256 || !std::isfinite(value)) return false;
    std::lock_guard lock(mutex_);
    auto& s = series_[name];
    if (s.count++ == 0) s.minimum = s.maximum = value;
    else { s.minimum = std::min(s.minimum, value); s.maximum = std::max(s.maximum, value); }
    s.sum += value;
    if (s.samples.size() < capacity_) s.samples.push_back(value);
    else s.samples[(s.count - 1) % capacity_] = value;
    return true;
}
AggregateSnapshot RollingAggregator::BuildSnapshot(const Series& s) const {
    AggregateSnapshot out;
    out.count = s.count; out.sum = s.sum; out.minimum = s.minimum; out.maximum = s.maximum;
    if (s.count == 0) return out;
    out.mean = s.sum / static_cast<double>(s.count);
    auto sorted = s.samples;
    std::sort(sorted.begin(), sorted.end());
    const auto quantile = [&sorted](double q) {
        if (sorted.empty()) return 0.0;
        const auto index = static_cast<std::size_t>(std::ceil(q * static_cast<double>(sorted.size())) - 1.0);
        return sorted[std::min(index, sorted.size() - 1)];
    };
    out.p50 = quantile(0.50); out.p95 = quantile(0.95); out.p99 = quantile(0.99);
    return out;
}
bool RollingAggregator::Snapshot(const std::string& name, AggregateSnapshot& out) const {
    std::lock_guard lock(mutex_);
    const auto it = series_.find(name);
    if (it == series_.end()) return false;
    out = BuildSnapshot(it->second);
    return true;
}
std::unordered_map<std::string, AggregateSnapshot> RollingAggregator::SnapshotAll() const {
    std::lock_guard lock(mutex_);
    std::unordered_map<std::string, AggregateSnapshot> result;
    result.reserve(series_.size());
    for (const auto& [name, series] : series_) result.emplace(name, BuildSnapshot(series));
    return result;
}
void RollingAggregator::Reset(const std::string& name) { std::lock_guard lock(mutex_); series_.erase(name); }
void RollingAggregator::ResetAll() { std::lock_guard lock(mutex_); series_.clear(); }
}
