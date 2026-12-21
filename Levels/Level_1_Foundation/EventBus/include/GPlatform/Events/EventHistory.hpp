#pragma once

#include "EventContext.hpp"
#include "EventResult.hpp"

#include <cstddef>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Events {

struct EventHistoryRecord {
    EventContext context;
    EventStatus status = EventStatus::Delivered;
    std::size_t delivered = 0;
    std::string reason;
    bool redacted = false;
};

struct EventHistoryFilter {
    EventId eventId{};
    std::string eventType;
    std::string source;
    std::string tenantId;
    std::string workspaceId;
    std::string channel;
    std::string traceIdHex;
    std::uint64_t correlationId = 0;
    std::uint64_t afterSequence = 0;
    std::optional<EventStatus> status;
    std::size_t limit = 100;
};

// Bounded in-memory diagnostics only. Durable audit records are written through EventAuditSink.
// The fixed-capacity circular store keeps append/oldest-record replacement O(1). Queries
// intentionally remain bounded scans until workload measurements justify secondary indexes.
class EventHistory final {
public:
    explicit EventHistory(std::size_t capacity = 4096) : slots_(capacity) {}

    void Append(EventHistoryRecord record) {
        if (record.reason.size() > 4096) {
            record.reason.resize(4096);
        }

        const auto classification = static_cast<unsigned>(record.context.classification);
        if (classification >= static_cast<unsigned>(DataClassification::Confidential)) {
            record.context.source.clear();
            record.context.producerId.clear();
            record.context.idempotencyKey.clear();
            record.context.traceIdHex.clear();
            record.context.spanId.clear();
            record.context.parentSpanId.clear();
            record.context.correlationId = 0;
            record.context.causationId = {};
            record.reason = "redacted by event classification policy";
            record.redacted = true;
        }
        if (classification >= static_cast<unsigned>(DataClassification::Restricted)) {
            record.context.tenantId.clear();
            record.context.workspaceId.clear();
            record.context.projectId.clear();
            record.context.partitionKey.clear();
            record.context.channel.clear();
        }

        std::scoped_lock lock(mutex_);
        if (slots_.empty()) {
            return;
        }

        if (size_ < slots_.size()) {
            const auto writeIndex = (head_ + size_) % slots_.size();
            slots_[writeIndex].emplace(std::move(record));
            ++size_;
            return;
        }

        slots_[head_].emplace(std::move(record));
        head_ = (head_ + 1) % slots_.size();
    }

    std::vector<EventHistoryRecord> Query(const EventHistoryFilter& filter = {}) const {
        std::scoped_lock lock(mutex_);
        std::vector<EventHistoryRecord> output;
        output.reserve(filter.limit < size_ ? filter.limit : size_);

        for (std::size_t offset = 0; offset < size_ && output.size() < filter.limit; ++offset) {
            const auto index = (head_ + size_ - 1 - offset) % slots_.size();
            const auto& record = *slots_[index];
            const auto& context = record.context;

            if ((filter.eventId && context.id != filter.eventId) ||
                (!filter.eventType.empty() && context.eventType != filter.eventType) ||
                (!filter.source.empty() && context.source != filter.source) ||
                (!filter.tenantId.empty() && context.tenantId != filter.tenantId) ||
                (!filter.workspaceId.empty() && context.workspaceId != filter.workspaceId) ||
                (!filter.channel.empty() && context.channel != filter.channel) ||
                (!filter.traceIdHex.empty() && context.traceIdHex != filter.traceIdHex) ||
                (filter.correlationId && context.correlationId != filter.correlationId) ||
                (filter.afterSequence && context.sequence <= filter.afterSequence) ||
                (filter.status && record.status != *filter.status)) {
                continue;
            }

            output.push_back(record);
        }

        return output;
    }

    std::size_t Size() const noexcept {
        std::scoped_lock lock(mutex_);
        return size_;
    }

    std::size_t Capacity() const noexcept {
        return slots_.size();
    }

private:
    mutable std::mutex mutex_;
    std::vector<std::optional<EventHistoryRecord>> slots_;
    std::size_t head_ = 0;
    std::size_t size_ = 0;
};

} // namespace GPlatform::Events
