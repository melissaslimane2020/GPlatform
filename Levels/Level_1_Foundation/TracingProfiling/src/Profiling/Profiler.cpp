#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"

namespace GPlatform::Diagnostics {
void Profiler::Record(std::string name, double milliseconds) {
    if (name.empty() || !std::isfinite(milliseconds) || milliseconds < 0.0) return;
    std::lock_guard lock(mutex_);
    auto& entry = data_.entries[std::move(name)];
    if (entry.calls == 0) { entry.minMs = milliseconds; entry.maxMs = milliseconds; }
    else { entry.minMs = (std::min)(entry.minMs, milliseconds); entry.maxMs = (std::max)(entry.maxMs, milliseconds); }
    ++entry.calls;
    entry.totalMs += milliseconds;
}
ProfileSnapshot Profiler::Snapshot() const { std::lock_guard lock(mutex_); return data_; }
void Profiler::Reset() { std::lock_guard lock(mutex_); data_ = {}; }
ProfileScope::ProfileScope(Profiler& profiler, std::string name)
    : profiler_(&profiler), name_(std::move(name)), start_(std::chrono::steady_clock::now()) {}
ProfileScope::~ProfileScope() {
    const auto milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start_).count();
    if (profiler_) profiler_->Record(std::move(name_), milliseconds);
}
} // namespace GPlatform::Diagnostics
