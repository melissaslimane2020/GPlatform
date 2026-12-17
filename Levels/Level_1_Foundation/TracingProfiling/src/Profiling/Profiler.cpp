#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"

namespace GPlatform::Diagnostics {
namespace {
double Quantile(std::vector<double>& sorted, double q) {
    if (sorted.empty()) return 0.0;
    const auto rank = static_cast<std::size_t>(std::ceil(q * static_cast<double>(sorted.size())));
    const auto index = (std::max)(std::size_t{1}, rank) - 1;
    return sorted[(std::min)(index, sorted.size() - 1)];
}
}

Profiler::Profiler(std::size_t maximumEntries, std::size_t samplesPerEntry)
    : maximumEntries_((std::min)((std::max)(std::size_t{1}, maximumEntries), std::size_t{4096})),
      samplesPerEntry_((std::min)((std::max)(std::size_t{1}, samplesPerEntry), std::size_t{4096})) {}

void Profiler::Record(std::string name, double milliseconds) {
    if (name.empty() || !std::isfinite(milliseconds) || milliseconds < 0.0) return;
    std::lock_guard lock(mutex_);
    auto found = data_.entries.find(name);
    if (found == data_.entries.end()) {
        if (data_.entries.size() >= maximumEntries_) {
            ++data_.droppedEntries;
            return;
        }
        found = data_.entries.emplace(name, ProfileEntry{}).first;
    }
    auto& entry = found->second;
    if (!std::isfinite(entry.totalMs + milliseconds)) { ++data_.droppedSamples; return; }
    if (entry.calls == 0) { entry.minMs = milliseconds; entry.maxMs = milliseconds; }
    else { entry.minMs = (std::min)(entry.minMs, milliseconds); entry.maxMs = (std::max)(entry.maxMs, milliseconds); }
    ++entry.calls;
    entry.totalMs += milliseconds;

    auto& window = samples_[name];
    if (window.size() == samplesPerEntry_) {
        window.pop_front();
        ++data_.droppedSamples;
    }
    window.push_back(milliseconds);
}

ProfileSnapshot Profiler::Snapshot() const {
    std::lock_guard lock(mutex_);
    auto snapshot = data_;
    for (auto& [name, entry] : snapshot.entries) {
        const auto found = samples_.find(name);
        if (found == samples_.end() || found->second.empty()) continue;
        std::vector<double> sorted(found->second.begin(), found->second.end());
        std::sort(sorted.begin(), sorted.end());
        entry.p50Ms = Quantile(sorted, 0.50);
        entry.p90Ms = Quantile(sorted, 0.90);
        entry.p95Ms = Quantile(sorted, 0.95);
        entry.p99Ms = Quantile(sorted, 0.99);
    }
    return snapshot;
}

void Profiler::Reset() {
    std::lock_guard lock(mutex_);
    data_ = {};
    samples_.clear();
}

ProfileScope::ProfileScope(Profiler& profiler, std::string name)
    : profiler_(&profiler), name_(std::move(name)), start_(std::chrono::steady_clock::now()) {}

ProfileScope::~ProfileScope() {
    const auto milliseconds = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start_).count();
    if (profiler_) profiler_->Record(std::move(name_), milliseconds);
}
} // namespace GPlatform::Diagnostics
