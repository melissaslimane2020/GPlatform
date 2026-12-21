#include <GPlatform/Events/EventHistory.hpp>

#include <cassert>
#include <string>

using namespace GPlatform::Events;

namespace {
EventHistoryRecord MakeRecord(std::uint64_t sequence, std::string type = "history.test") {
    EventHistoryRecord record;
    record.context.sequence = sequence;
    record.context.eventType = std::move(type);
    record.context.source = "unit-test";
    record.context.tenantId = "tenant-a";
    record.context.workspaceId = "workspace-a";
    record.context.channel = "events";
    record.context.traceIdHex = "0123456789abcdef0123456789abcdef";
    record.context.correlationId = sequence + 100;
    record.status = sequence % 2 == 0 ? EventStatus::Delivered : EventStatus::ListenerFailed;
    return record;
}
}

int main() {
    {
        EventHistory history(3);
        assert(history.Capacity() == 3);
        assert(history.Size() == 0);

        history.Append(MakeRecord(1));
        history.Append(MakeRecord(2));
        history.Append(MakeRecord(3));
        assert(history.Size() == 3);

        const auto initial = history.Query();
        assert(initial.size() == 3);
        assert(initial[0].context.sequence == 3);
        assert(initial[1].context.sequence == 2);
        assert(initial[2].context.sequence == 1);

        // Repeated wraparound replaces only the oldest slot and preserves newest-first order.
        history.Append(MakeRecord(4));
        history.Append(MakeRecord(5));
        history.Append(MakeRecord(6));
        assert(history.Size() == 3);
        const auto wrapped = history.Query();
        assert(wrapped.size() == 3);
        assert(wrapped[0].context.sequence == 6);
        assert(wrapped[1].context.sequence == 5);
        assert(wrapped[2].context.sequence == 4);
    }

    {
        EventHistory history(8);
        auto first = MakeRecord(10, "alpha");
        first.context.source = "renderer";
        first.context.channel = "graphics";
        first.status = EventStatus::Delivered;
        const auto firstId = first.context.id;
        history.Append(std::move(first));

        auto second = MakeRecord(11, "beta");
        second.context.source = "audio";
        second.status = EventStatus::ListenerFailed;
        history.Append(std::move(second));

        EventHistoryFilter filter;
        filter.eventId = firstId;
        auto byId = history.Query(filter);
        assert(byId.size() == 1 && byId.front().context.sequence == 10);

        filter = {};
        filter.eventType = "beta";
        filter.source = "audio";
        filter.status = EventStatus::ListenerFailed;
        auto byFields = history.Query(filter);
        assert(byFields.size() == 1 && byFields.front().context.sequence == 11);

        filter = {};
        filter.afterSequence = 10;
        filter.limit = 1;
        auto afterSequence = history.Query(filter);
        assert(afterSequence.size() == 1 && afterSequence.front().context.sequence == 11);

        filter = {};
        filter.traceIdHex = "0123456789abcdef0123456789abcdef";
        filter.correlationId = 111;
        filter.tenantId = "tenant-a";
        filter.workspaceId = "workspace-a";
        filter.channel = "events";
        assert(history.Query(filter).size() == 1);
    }

    {
        EventHistory history(2);
        auto confidential = MakeRecord(20);
        confidential.context.classification = DataClassification::Confidential;
        confidential.context.producerId = "private-producer";
        confidential.context.idempotencyKey = "private-key";
        confidential.reason = "sensitive diagnostic detail";
        history.Append(std::move(confidential));

        const auto records = history.Query();
        assert(records.size() == 1);
        assert(records.front().redacted);
        assert(records.front().context.source.empty());
        assert(records.front().context.traceIdHex.empty());
        assert(records.front().context.correlationId == 0);
        assert(records.front().context.producerId.empty());
        assert(records.front().context.idempotencyKey.empty());
        assert(records.front().reason == "redacted by event classification policy");

        auto restricted = MakeRecord(21);
        restricted.context.classification = DataClassification::Restricted;
        history.Append(std::move(restricted));
        const auto restrictedRecords = history.Query();
        assert(restrictedRecords.size() == 2);
        assert(restrictedRecords.front().context.tenantId.empty());
        assert(restrictedRecords.front().context.workspaceId.empty());
        assert(restrictedRecords.front().context.channel.empty());
    }

    {
        EventHistory zeroCapacity(0);
        zeroCapacity.Append(MakeRecord(1));
        assert(zeroCapacity.Capacity() == 0);
        assert(zeroCapacity.Size() == 0);
        assert(zeroCapacity.Query().empty());
    }

    {
        EventHistory history(2);
        auto oversizedReason = MakeRecord(1);
        oversizedReason.reason.assign(5000, 'x');
        history.Append(std::move(oversizedReason));
        const auto records = history.Query();
        assert(records.size() == 1);
        assert(records.front().reason.size() == 4096);

        EventHistoryFilter noResults;
        noResults.limit = 0;
        assert(history.Query(noResults).empty());
    }

    return 0;
}
