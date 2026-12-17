#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <stdexcept>
#include <utility>
#include <vector>

namespace GPlatform::Diagnostics {

struct MetricDescriptor {
    std::string name;
    std::string description;
    std::string unit;
};

class MetricBase {
public:
    explicit MetricBase(MetricDescriptor descriptor) : descriptor_(std::move(descriptor)) {}
    virtual ~MetricBase() = default;
    [[nodiscard]] const MetricDescriptor& Descriptor() const noexcept { return descriptor_; }
private:
    MetricDescriptor descriptor_;
};

class Counter final : public MetricBase {
public:
    explicit Counter(MetricDescriptor descriptor) : MetricBase(std::move(descriptor)) {}
    void Add(std::uint64_t amount = 1) noexcept {
        auto current = value_.load(std::memory_order_relaxed);
        while (current != (std::numeric_limits<std::uint64_t>::max)()) {
            const auto remaining = (std::numeric_limits<std::uint64_t>::max)() - current;
            const auto next = amount > remaining ? (std::numeric_limits<std::uint64_t>::max)() : current + amount;
            if (value_.compare_exchange_weak(current, next, std::memory_order_relaxed,
                std::memory_order_relaxed)) return;
        }
    }
    [[nodiscard]] std::uint64_t Value() const noexcept { return value_.load(std::memory_order_relaxed); }
private:
    std::atomic<std::uint64_t> value_{0};
};

class Gauge final : public MetricBase {
public:
    explicit Gauge(MetricDescriptor descriptor) : MetricBase(std::move(descriptor)) {}
    bool Set(double value) noexcept {
        if (!std::isfinite(value)) return false;
        value_.store(value, std::memory_order_relaxed);
        return true;
    }
    bool Add(double delta) noexcept {
        if (!std::isfinite(delta)) return false;
        double current = value_.load(std::memory_order_relaxed);
        for (;;) {
            const double next = current + delta;
            if (!std::isfinite(next)) return false;
            if (value_.compare_exchange_weak(current, next,
                std::memory_order_relaxed, std::memory_order_relaxed)) return true;
        }
    }
    [[nodiscard]] double Value() const noexcept { return value_.load(std::memory_order_relaxed); }
private:
    std::atomic<double> value_{0.0};
};

struct HistogramSnapshot {
    std::uint64_t count{0};
    double sum{0.0};
    double min{0.0};
    double max{0.0};
    std::vector<double> upperBounds;
    std::vector<std::uint64_t> bucketCounts;
};

class Histogram final : public MetricBase {
public:
    Histogram(MetricDescriptor descriptor, std::vector<double> upperBounds)
        : MetricBase(std::move(descriptor)), upperBounds_(std::move(upperBounds)) {
        if (upperBounds_.size() > 256) throw std::invalid_argument("Histogram supports at most 256 explicit bounds");
        if (std::any_of(upperBounds_.begin(), upperBounds_.end(),
            [](double value) { return !std::isfinite(value); }))
            throw std::invalid_argument("Histogram bounds must be finite");
        std::sort(upperBounds_.begin(), upperBounds_.end());
        upperBounds_.erase(std::unique(upperBounds_.begin(), upperBounds_.end()), upperBounds_.end());
        bucketCounts_.resize(upperBounds_.size() + 1, 0);
    }

    bool Record(double value) {
        if (!std::isfinite(value)) return false;
        std::lock_guard lock(mutex_);
        const auto bucket = static_cast<std::size_t>(
            std::upper_bound(upperBounds_.begin(), upperBounds_.end(), value) - upperBounds_.begin());
        if (!std::isfinite(sum_ + value)) return false;
        ++bucketCounts_[bucket];
        if (count_ == 0) min_ = max_ = value;
        else { min_ = (std::min)(min_, value); max_ = (std::max)(max_, value); }
        ++count_;
        sum_ += value;
        return true;
    }

    [[nodiscard]] HistogramSnapshot Snapshot() const {
        std::lock_guard lock(mutex_);
        return {count_, sum_, min_, max_, upperBounds_, bucketCounts_};
    }

    // Returns the upper bound of the bucket containing the requested rank.
    // The final overflow bucket has no finite upper bound and returns nullopt.
    [[nodiscard]] std::optional<double> Quantile(double quantile) const {
        if (!std::isfinite(quantile) || quantile < 0.0 || quantile > 1.0) return std::nullopt;
        std::lock_guard lock(mutex_);
        if (count_ == 0) return std::nullopt;
        const auto rank = static_cast<std::uint64_t>(
            std::ceil(quantile * static_cast<double>(count_)));
        const auto target = (std::max)(std::uint64_t{1}, rank);
        std::uint64_t cumulative = 0;
        for (std::size_t i = 0; i < bucketCounts_.size(); ++i) {
            cumulative += bucketCounts_[i];
            if (cumulative >= target) {
                if (i >= upperBounds_.size()) return std::nullopt;
                return upperBounds_[i];
            }
        }
        return std::nullopt;
    }

private:
    std::vector<double> upperBounds_;
    mutable std::mutex mutex_;
    std::vector<std::uint64_t> bucketCounts_;
    std::uint64_t count_{0};
    double sum_{0.0};
    double min_{0.0};
    double max_{0.0};
};

class MetricRegistry final {
public:
    explicit MetricRegistry(std::size_t maximumMetrics = 1024)
        : maximumMetrics_((std::min)((std::max)(std::size_t{1}, maximumMetrics), std::size_t{4096})) {}

    [[nodiscard]] std::shared_ptr<Counter> GetOrCreateCounter(MetricDescriptor descriptor) {
        return GetOrCreate<Counter>(std::move(descriptor));
    }
    [[nodiscard]] std::shared_ptr<Gauge> GetOrCreateGauge(MetricDescriptor descriptor) {
        return GetOrCreate<Gauge>(std::move(descriptor));
    }
    [[nodiscard]] std::shared_ptr<Histogram> GetOrCreateHistogram(
        MetricDescriptor descriptor, std::vector<double> bounds) {
        return GetOrCreate<Histogram>(std::move(descriptor), std::move(bounds));
    }
    [[nodiscard]] std::size_t Size() const {
        std::lock_guard lock(mutex_);
        return metrics_.size();
    }
    [[nodiscard]] std::size_t Capacity() const noexcept { return maximumMetrics_; }

private:
    template <typename T, typename... Args>
    std::shared_ptr<T> GetOrCreate(MetricDescriptor descriptor, Args&&... args) {
        if (descriptor.name.empty() || descriptor.name.size() > 192) return {};
        std::lock_guard lock(mutex_);
        const auto found = metrics_.find(descriptor.name);
        if (found != metrics_.end()) return std::dynamic_pointer_cast<T>(found->second);
        if (metrics_.size() >= maximumMetrics_) return {};
        auto metric = std::make_shared<T>(std::move(descriptor), std::forward<Args>(args)...);
        metrics_.emplace(metric->Descriptor().name, metric);
        return metric;
    }

    const std::size_t maximumMetrics_;
    mutable std::mutex mutex_;
    std::map<std::string, std::shared_ptr<MetricBase>, std::less<>> metrics_;
};

} // namespace GPlatform::Diagnostics
