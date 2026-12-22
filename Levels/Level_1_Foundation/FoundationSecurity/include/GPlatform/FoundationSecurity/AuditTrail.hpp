#pragma once

#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GPlatform::FoundationSecurity {

enum class AuditOutcome { Allowed, Denied, Authenticated, AuthenticationFailed };

struct AuditRecord {
    std::uint64_t sequence{0};
    std::string category;
    std::string subject;
    std::string tenant;
    std::string action;
    std::string resource;
    AuditOutcome outcome{AuditOutcome::Denied};
    std::string reason;
};

// Bounded, thread-safe process-local audit buffer. It deliberately does not claim
// durability: hosts requiring compliance-grade retention must drain records to a
// protected append-only store and monitor export failures.
class AuditTrail final {
public:
    explicit AuditTrail(std::size_t capacity = 4096) : capacity_(capacity) {}

    [[nodiscard]] bool Append(AuditRecord record) {
        if (capacity_ == 0 || record.category.empty() || record.action.empty())
            return false;
        std::lock_guard lock(mutex_);
        record.sequence = next_sequence_++;
        if (next_sequence_ == 0) next_sequence_ = 1;
        if (records_.size() == capacity_) records_.pop_front();
        records_.push_back(std::move(record));
        return true;
    }

    [[nodiscard]] std::vector<AuditRecord> Snapshot() const {
        std::lock_guard lock(mutex_);
        return {records_.begin(), records_.end()};
    }

    [[nodiscard]] std::uint64_t NextSequence() const {
        std::lock_guard lock(mutex_);
        return next_sequence_;
    }

    [[nodiscard]] std::size_t Capacity() const noexcept { return capacity_; }

private:
    const std::size_t capacity_;
    mutable std::mutex mutex_;
    std::deque<AuditRecord> records_;
    std::uint64_t next_sequence_{1};
};

} // namespace GPlatform::FoundationSecurity
