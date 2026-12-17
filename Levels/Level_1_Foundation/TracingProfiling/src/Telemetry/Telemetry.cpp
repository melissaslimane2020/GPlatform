#include "GPlatform/Diagnostics/Telemetry/Telemetry.hpp"
#include <algorithm>
#include <cmath>
#include <type_traits>
#include <utility>
namespace GPlatform::Diagnostics {
namespace {
std::size_t AttributeBytes(const TelemetryAttribute& attribute) {
    std::size_t bytes = attribute.key.size();
    std::visit([&bytes](const auto& value) {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, std::string>) bytes += value.size();
        else bytes += sizeof(T);
    }, attribute.value);
    return bytes;
}
}
TelemetryRecorder::TelemetryRecorder(std::size_t capacity)
    : capacity_((std::min)((std::max)(std::size_t{1}, capacity), std::size_t{8192})), events_(capacity_) {}
bool TelemetryRecorder::Record(std::string name, std::vector<TelemetryAttribute> attributes) {
    if (name.empty() || name.size() > 256 || attributes.size() > 64) {
        std::lock_guard lock(mutex_); ++rejected_; return false;
    }
    std::size_t bytes = name.size();
    for (const auto& attribute : attributes) {
        if (attribute.key.empty() || attribute.key.size() > 128) {
            std::lock_guard lock(mutex_); ++rejected_; return false;
        }
        if (const auto* number = std::get_if<double>(&attribute.value); number && !std::isfinite(*number)) {
            std::lock_guard lock(mutex_); ++rejected_; return false;
        }
        const auto amount = AttributeBytes(attribute);
        if (amount > MaxEventBytes || bytes > MaxEventBytes - amount) {
            std::lock_guard lock(mutex_); ++oversized_; return false;
        }
        bytes += amount;
    }
    std::lock_guard lock(mutex_);
    const auto index = (head_ + size_) % capacity_;
    TelemetryEvent event{nextSequence_++, std::chrono::system_clock::now(),
        std::move(name), std::move(attributes), std::chrono::steady_clock::now()};
    if (size_ == capacity_) { events_[head_] = std::move(event); head_ = (head_ + 1) % capacity_; ++dropped_; }
    else { events_[index] = std::move(event); ++size_; }
    return true;
}
TelemetrySnapshot TelemetryRecorder::Snapshot() const {
    std::lock_guard lock(mutex_);
    TelemetrySnapshot result;
    result.events.reserve(size_);
    for (std::size_t i = 0; i < size_; ++i) result.events.push_back(events_[(head_ + i) % capacity_]);
    result.dropped = dropped_; result.rejected = rejected_; result.oversized = oversized_;
    return result;
}
std::vector<TelemetryEvent> TelemetryRecorder::Drain() {
    std::lock_guard lock(mutex_);
    std::vector<TelemetryEvent> result; result.reserve(size_);
    for (std::size_t i = 0; i < size_; ++i) result.push_back(std::move(events_[(head_ + i) % capacity_]));
    head_ = 0; size_ = 0;
    return result;
}
void TelemetryRecorder::Clear() {
    std::lock_guard lock(mutex_);
    for (auto& event : events_) event = {};
    head_ = 0; size_ = 0; dropped_ = 0; rejected_ = 0; oversized_ = 0;
}
std::size_t TelemetryRecorder::Capacity() const noexcept { return capacity_; }
}
