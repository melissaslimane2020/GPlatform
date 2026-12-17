#pragma once

#include "Engine/Memory/MemoryManager.hpp"
#include "GPlatform/Diagnostics/Metrics/Metrics.hpp"

#include <memory>
#include <mutex>

namespace GPlatform::Diagnostics::Adapters {

class MemoryMetricsAdapter final {
public:
    explicit MemoryMetricsAdapter(MetricRegistry& registry)
        : globalUsed_(registry.GetOrCreateGauge({"gplatform.memory.global.used_bytes", "Live governed bytes", "bytes"})),
          globalLimit_(registry.GetOrCreateGauge({"gplatform.memory.global.limit_bytes", "Global governed byte limit", "bytes"})),
          globalPeak_(registry.GetOrCreateGauge({"gplatform.memory.global.peak_bytes", "Peak governed bytes", "bytes"})),
          reservations_(registry.GetOrCreateCounter({"gplatform.memory.reservations", "Successful resource reservations", "count"})),
          rejections_(registry.GetOrCreateCounter({"gplatform.memory.rejections", "Rejected resource reservations", "count"})) {}

    [[nodiscard]] bool Valid() const noexcept {
        return globalUsed_ && globalLimit_ && globalPeak_ && reservations_ && rejections_;
    }

    // Reads counters from the actual MemoryManager governor; no scene-size or
    // allocation estimate is substituted for allocator-owned measurements.
    bool Refresh(const Engine::MemoryManager& memory) {
        if (!Valid()) return false;
        std::lock_guard lock(mutex_);
        const auto snapshot = memory.resource_snapshot();
        if (!globalUsed_->Set(static_cast<double>(snapshot.global_used)) ||
            !globalLimit_->Set(static_cast<double>(snapshot.global_limit)) ||
            !globalPeak_->Set(static_cast<double>(snapshot.global_peak))) return false;

        if (snapshot.total_reservations >= lastReservations_)
            reservations_->Add(snapshot.total_reservations - lastReservations_);
        if (snapshot.total_rejections >= lastRejections_)
            rejections_->Add(snapshot.total_rejections - lastRejections_);
        lastReservations_ = snapshot.total_reservations;
        lastRejections_ = snapshot.total_rejections;
        return true;
    }

private:
    std::shared_ptr<Gauge> globalUsed_;
    std::shared_ptr<Gauge> globalLimit_;
    std::shared_ptr<Gauge> globalPeak_;
    std::shared_ptr<Counter> reservations_;
    std::shared_ptr<Counter> rejections_;
    std::mutex mutex_;
    std::uint64_t lastReservations_{0};
    std::uint64_t lastRejections_{0};
};

} // namespace GPlatform::Diagnostics::Adapters
