#include "GPlatform/Diagnostics/Telemetry/Telemetry.hpp"
#include <algorithm>
#include <cmath>
#include <utility>
namespace GPlatform::Diagnostics {
TelemetryRecorder::TelemetryRecorder(std::size_t capacity) : capacity_(std::max<std::size_t>(1, capacity)) { events_.reserve(capacity_); }
bool TelemetryRecorder::Record(std::string name, std::vector<TelemetryAttribute> attributes) {
 if (name.empty() || name.size() > 256 || attributes.size() > 64) return false;
 for (const auto& attribute : attributes) {
  if (attribute.key.empty() || attribute.key.size() > 128) return false;
  if (const auto* number = std::get_if<double>(&attribute.value); number && !std::isfinite(*number)) return false;
 }
 std::lock_guard lock(mutex_);
 if (events_.size() == capacity_) { events_.erase(events_.begin()); ++dropped_; }
 events_.push_back({nextSequence_++, std::chrono::system_clock::now(), std::move(name), std::move(attributes)});
 return true;
}
TelemetrySnapshot TelemetryRecorder::Snapshot() const { std::lock_guard lock(mutex_); return {events_, dropped_}; }
std::vector<TelemetryEvent> TelemetryRecorder::Drain() {
 std::lock_guard lock(mutex_); std::vector<TelemetryEvent> result; result.swap(events_); events_.reserve(capacity_); return result;
}
void TelemetryRecorder::Clear() { std::lock_guard lock(mutex_); events_.clear(); dropped_ = 0; }
std::size_t TelemetryRecorder::Capacity() const noexcept { return capacity_; }
}
