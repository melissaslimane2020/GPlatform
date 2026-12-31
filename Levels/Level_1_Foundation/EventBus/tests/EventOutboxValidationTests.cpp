#include <GPlatform/Events/EventOutbox.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <limits>
#include <string>

using namespace GPlatform::Events;

int main() {
    const auto path = std::filesystem::temp_directory_path() /
        "gplatform-event-outbox-validation-tests.journal";
    std::error_code ec;
    std::filesystem::remove(path, ec);

    {
        EventOutbox outbox(path);

        // Admission validation must reject invalid envelopes before changing
        // either the durable journal or the in-memory pending index.
        OutboxEvent invalid;
        invalid.id = EventId{900};
        invalid.type = "validation.admission";
        invalid.sequence = 1;

        const auto rejectsWithoutMutation = [&](OutboxEvent candidate) {
            bool inserted = true;
            assert(!outbox.Append(candidate, &inserted));
            assert(!inserted);
            assert(outbox.Size() == 0);
            assert(outbox.Pending().empty());
        };

        auto candidate = invalid;
        candidate.id = EventId{};
        rejectsWithoutMutation(candidate);

        candidate = invalid;
        candidate.type.clear();
        rejectsWithoutMutation(candidate);

        candidate = invalid;
        candidate.schemaVersion = 0;
        rejectsWithoutMutation(candidate);

        candidate = invalid;
        candidate.createdAtUnixMs = -1;
        rejectsWithoutMutation(candidate);

        candidate = invalid;
        candidate.publishedAtUnixMs = -1;
        rejectsWithoutMutation(candidate);

        candidate = invalid;
        candidate.expiresAtUnixMs = -1;
        rejectsWithoutMutation(candidate);

        candidate = invalid;
        candidate.priority = 5;
        rejectsWithoutMutation(candidate);

        candidate = invalid;
        candidate.classification = 4;
        rejectsWithoutMutation(candidate);

        OutboxEvent event;
        event.id = EventId{901};
        event.type = "validation.boundaries";
        event.sequence = 1;
        event.destinationPeer = "peer-a";
        event.destinationTopic = "topic-a";

        bool inserted = false;
        assert(outbox.Append(event, &inserted));
        assert(inserted);

        // Re-appending an identical pending event is an idempotent success,
        // and must not create another durable or in-memory entry.
        inserted = true;
        assert(outbox.Append(event, &inserted));
        assert(!inserted);
        assert(outbox.Size() == 1);

        // Reusing a pending identity with different immutable content is a
        // conflict and must leave the original event untouched.
        auto conflicting = event;
        conflicting.type = "validation.conflicting";
        inserted = true;
        assert(!outbox.Append(conflicting, &inserted));
        assert(!inserted);
        assert(outbox.Size() == 1);
        assert(outbox.Pending().front().type == event.type);

        // Reject invalid retry timelines without mutating durable or in-memory state.
        assert(!outbox.RecordAttempt(event.id, -1, 10, 10));
        assert(!outbox.RecordAttempt(event.id, 10, 9, 10));
        assert(!outbox.RecordAttempt(event.id, 10, 11, 10));
        assert(!outbox.RecordAttempt(EventId{999}, 10, 11, 11));
        auto pending = outbox.Pending();
        assert(pending.size() == 1);
        assert(pending.front().retryAttempts == 0);
        assert(pending.front().lastAttemptAtUnixMs == 0);
        assert(pending.front().ackDeadlineUnixMs == 0);

        assert(outbox.RecordAttempt(event.id, 100, 150, 175));
        pending = outbox.Pending();
        assert(pending.front().retryAttempts == 1);
        assert(pending.front().lastAttemptAtUnixMs == 100);
        assert(pending.front().ackDeadlineUnixMs == 150);
        assert(pending.front().nextAttemptAtUnixMs == 175);

        // A retry may be postponed, but cannot erase its attempt history.
        assert(!outbox.ScheduleRetry(event.id, -1, "invalid time"));
        assert(!outbox.ScheduleRetry(EventId{999}, 200, "unknown event"));
        assert(!outbox.ScheduleRetry(event.id, 200, std::string(1024 * 1024 + 1, 'x')));
        assert(outbox.ScheduleRetry(event.id, 200, "ACK deadline elapsed"));
        pending = outbox.Pending();
        assert(pending.front().retryAttempts == 1);
        assert(pending.front().ackDeadlineUnixMs == 0);
        assert(pending.front().nextAttemptAtUnixMs == 200);
        assert(pending.front().lastError == "ACK deadline elapsed");

        assert(!outbox.ResetRetry(event.id, -1, "invalid reset"));
        assert(!outbox.ResetRetry(EventId{999}, 300, "unknown event"));
        assert(outbox.ResetRetry(event.id, 300, "operator redrive"));
        pending = outbox.Pending();
        assert(pending.front().retryAttempts == 0);
        assert(pending.front().lastAttemptAtUnixMs == 0);
        assert(pending.front().ackDeadlineUnixMs == 0);
        assert(pending.front().nextAttemptAtUnixMs == 300);
        assert(pending.front().lastError == "operator redrive");
    }

    // Retry state must survive journal replay exactly, including a manual redrive.
    {
        EventOutbox recovered(path);
        const auto pending = recovered.Pending();
        assert(pending.size() == 1);
        assert(pending.front().id == EventId{901});
        assert(pending.front().retryAttempts == 0);
        assert(pending.front().nextAttemptAtUnixMs == 300);
        assert(pending.front().lastError == "operator redrive");

        assert(!recovered.Acknowledge(EventId{}));
        assert(!recovered.Acknowledge(EventId{999}));
        assert(recovered.Acknowledge(EventId{901}));
        assert(recovered.Acknowledge(EventId{901})); // Idempotent duplicate ACK.
        assert(recovered.Size() == 0);
    }

    {
        EventOutbox recovered(path);
        assert(recovered.Size() == 0);
        assert(recovered.Pending().empty());
        assert(recovered.Acknowledge(EventId{901})); // ACK tombstone survives restart.
    }

    std::filesystem::remove(path, ec);
    return 0;
}
