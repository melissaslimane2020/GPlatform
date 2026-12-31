#include <GPlatform/Events/EventOutbox.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <string>
#include <system_error>

using namespace GPlatform::Events;

int main()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::temp_directory_path() /
        ("gplatform-outbox-retry-state-" + std::to_string(nonce) + ".journal");
    const auto cleanup = [&] {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        auto lockPath = path;
        lockPath += ".lock";
        std::filesystem::remove(lockPath, ignored);
    };

    constexpr EventId eventId{0xBACC01};
    constexpr EventId missingId{0xBACC02};

    {
        EventOutbox outbox(path);
        OutboxEvent event;
        event.id = eventId;
        event.type = "retry.state.transition";
        event.destinationPeer = "retry-peer";
        event.destinationTopic = "retry-topic";
        assert(outbox.Append(event));

        // Invalid timestamps, deadlines, and unknown identities must not
        // mutate the durable retry state.
        assert(!outbox.RecordAttempt(eventId, -1, 10, 10));
        assert(!outbox.RecordAttempt(eventId, 10, 9, 10));
        assert(!outbox.RecordAttempt(eventId, 10, 11, 10));
        assert(!outbox.RecordAttempt(missingId, 10, 11, 11));
        assert(!outbox.ScheduleRetry(eventId, -1, "invalid time"));
        assert(!outbox.ScheduleRetry(missingId, 20, "unknown event"));
        assert(!outbox.ResetRetry(eventId, -1, "invalid time"));
        assert(!outbox.ResetRetry(missingId, 20, "unknown event"));

        assert(outbox.RecordAttempt(eventId, 100, 150, 175));
        auto pending = outbox.Pending();
        assert(pending.size() == 1);
        assert(pending.front().retryAttempts == 1);
        assert(pending.front().lastAttemptAtUnixMs == 100);
        assert(pending.front().ackDeadlineUnixMs == 150);
        assert(pending.front().nextAttemptAtUnixMs == 175);
        assert(pending.front().lastError.empty());

        // Scheduling a transport retry clears the expired ACK deadline but
        // retains the attempt count and records the diagnostic.
        assert(outbox.ScheduleRetry(eventId, 225, "connection reset"));
        pending = outbox.Pending();
        assert(pending.size() == 1);
        assert(pending.front().retryAttempts == 1);
        assert(pending.front().lastAttemptAtUnixMs == 100);
        assert(pending.front().ackDeadlineUnixMs == 0);
        assert(pending.front().nextAttemptAtUnixMs == 225);
        assert(pending.front().lastError == "connection reset");

        // An operator-directed reset starts a fresh retry budget while
        // preserving a durable explanation and an immediately eligible time.
        assert(outbox.ResetRetry(eventId, 300, "operator requested retry reset"));
        pending = outbox.Pending();
        assert(pending.size() == 1);
        assert(pending.front().retryAttempts == 0);
        assert(pending.front().lastAttemptAtUnixMs == 0);
        assert(pending.front().ackDeadlineUnixMs == 0);
        assert(pending.front().nextAttemptAtUnixMs == 300);
        assert(pending.front().lastError == "operator requested retry reset");
    }

    // The final retry state must survive journal replay exactly, not merely
    // remain correct in the original process's in-memory map.
    {
        EventOutbox recovered(path);
        const auto pending = recovered.Pending();
        assert(pending.size() == 1);
        assert(pending.front().id == eventId);
        assert(pending.front().retryAttempts == 0);
        assert(pending.front().lastAttemptAtUnixMs == 0);
        assert(pending.front().ackDeadlineUnixMs == 0);
        assert(pending.front().nextAttemptAtUnixMs == 300);
        assert(pending.front().lastError == "operator requested retry reset");

        // A subsequent attempt after recovery advances the reset state and
        // remains recoverable after another reopen.
        assert(recovered.RecordAttempt(eventId, 350, 400, 425));
    }

    {
        EventOutbox recoveredAgain(path);
        const auto pending = recoveredAgain.Pending();
        assert(pending.size() == 1);
        assert(pending.front().retryAttempts == 1);
        assert(pending.front().lastAttemptAtUnixMs == 350);
        assert(pending.front().ackDeadlineUnixMs == 400);
        assert(pending.front().nextAttemptAtUnixMs == 425);
        assert(pending.front().lastError.empty());
    }

    cleanup();
    return 0;
}
