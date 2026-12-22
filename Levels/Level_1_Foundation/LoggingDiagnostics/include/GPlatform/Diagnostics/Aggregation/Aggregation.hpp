#pragma once
#include "GPlatform/Diagnostics/Export.hpp"
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace GPlatform::Diagnostics {
struct AggregateSnapshot {
    std::uint64_t count{};
    double sum{}, minimum{}, maximum{}, mean{}, p50{}, p95{}, p99{};
};
class GPLATFORM_DIAGNOSTICS_API RollingAggregator {
public:
    explicit RollingAggregator(std::size_t sampleCapacity = 4096);
    bool Observe(const std::string& series, double value);
    bool Snapshot(const std::string& series, AggregateSnapshot& out) const;
    std::unordered_map<std::string, AggregateSnapshot> SnapshotAll() const;
    void Reset(const std::string& series);
    void ResetAll();
private:
    struct Series { std::uint64_t count{}; double sum{}, minimum{}, maximum{}; std::vector<double> samples; };
    AggregateSnapshot BuildSnapshot(const Series&) const;
    const std::size_t capacity_;
    mutable std::mutex mutex_;
    std::unordered_map<std::string, Series> series_;
};
}
