#pragma once
#include "GPlatform/Diagnostics/Export.hpp"
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <variant>
#include <vector>
#include <cstddef>

namespace GPlatform::Diagnostics {
using TelemetryValue = std::variant<std::string, std::int64_t, double, bool>;
struct TelemetryAttribute { std::string key; TelemetryValue value; };
struct TelemetryEvent {
    std::uint64_t sequence{};
    std::chrono::system_clock::time_point timestamp{};
    std::string name;
    std::vector<TelemetryAttribute> attributes;
    std::chrono::steady_clock::time_point monotonicTimestamp{};
};
struct TelemetrySnapshot { std::vector<TelemetryEvent> events; std::uint64_t dropped{}; std::uint64_t rejected{}; std::uint64_t oversized{}; };

class GPLATFORM_DIAGNOSTICS_API TelemetryRecorder {
public:
    explicit TelemetryRecorder(std::size_t capacity = 8192);
    bool Record(std::string name, std::vector<TelemetryAttribute> attributes = {});
    TelemetrySnapshot Snapshot() const;
    std::vector<TelemetryEvent> Drain();
    void Clear();
    std::size_t Capacity() const noexcept;
private:
    const std::size_t capacity_;
    mutable std::mutex mutex_;
    static constexpr std::size_t MaxEventBytes = 16 * 1024;
    std::vector<TelemetryEvent> events_;
    std::size_t head_{0};
    std::size_t size_{0};
    std::uint64_t nextSequence_{1};
    std::uint64_t dropped_{};
    std::uint64_t rejected_{};
    std::uint64_t oversized_{};
};
}
