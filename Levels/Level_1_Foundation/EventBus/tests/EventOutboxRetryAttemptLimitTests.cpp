#include <GPlatform/Events/EventOutbox.hpp>
#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <string>
#include <system_error>
#include <vector>

using namespace GPlatform::Events;

namespace {
void Put(std::vector<std::byte>& bytes, std::uint64_t value, unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        bytes.push_back(static_cast<std::byte>((value >> (i * 8)) & 0xff));
}

std::vector<std::byte> MaximumRetryRecord(EventId id)
{
    std::vector<std::byte> bytes;
    Put(bytes, 0x3152544f, 4); // Outbox retry record magic.
    Put(bytes, id.value, 8);
    Put(bytes, std::numeric_limits<std::uint32_t>::max(), 4);
    Put(bytes, 100, 8);
    Put(bytes, 150, 8);
    Put(bytes, 175, 8);
    Put(bytes, 0, 4); // Empty lastError.
    return bytes;
}
}

int main()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::temp_directory_path() /
        ("gplatform-outbox-retry-limit-" + std::to_string(nonce) + ".journal");
    const auto cleanup = [&] {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        auto lockPath = path;
        lockPath += ".lock";
        std::filesystem::remove(lockPath, ignored);
    };

    constexpr EventId eventId{0xBACC10};
    {
        EventOutbox outbox(path);
        OutboxEvent event;
        event.id = eventId;
        event.type = "retry.attempt.limit";
        assert(outbox.Append(event));
    }

    // Seed the persisted boundary directly so the test does not need billions
    // of attempts to exercise the uint32_t saturation path.
    {
        EventJournal journal(path);
        const auto record = MaximumRetryRecord(eventId);
        assert(journal.Append("OutboxRetry", record));
    }

    {
        EventOutbox outbox(path);
        auto pending = outbox.Pending();
        assert(pending.size() == 1);
        assert(pending.front().retryAttempts == std::numeric_limits<std::uint32_t>::max());
        assert(pending.front().lastAttemptAtUnixMs == 100);
        assert(pending.front().ackDeadlineUnixMs == 150);
        assert(pending.front().nextAttemptAtUnixMs == 175);

        // Saturation must fail closed and preserve every persisted field.
        assert(!outbox.RecordAttempt(eventId, 200, 250, 275));
        pending = outbox.Pending();
        assert(pending.front().retryAttempts == std::numeric_limits<std::uint32_t>::max());
        assert(pending.front().lastAttemptAtUnixMs == 100);
        assert(pending.front().ackDeadlineUnixMs == 150);
        assert(pending.front().nextAttemptAtUnixMs == 175);

        // Scheduling remains available at the limit without wrapping the count.
        assert(outbox.ScheduleRetry(eventId, 300, "attempt limit reached"));
        pending = outbox.Pending();
        assert(pending.front().retryAttempts == std::numeric_limits<std::uint32_t>::max());
        assert(pending.front().ackDeadlineUnixMs == 0);
        assert(pending.front().nextAttemptAtUnixMs == 300);
        assert(pending.front().lastError == "attempt limit reached");
    }

    // The saturated count and scheduled diagnostic must survive replay.
    {
        EventOutbox recovered(path);
        auto pending = recovered.Pending();
        assert(pending.size() == 1);
        assert(pending.front().retryAttempts == std::numeric_limits<std::uint32_t>::max());
        assert(pending.front().nextAttemptAtUnixMs == 300);
        assert(pending.front().lastError == "attempt limit reached");

        // An explicit operator reset is the only path back to an incrementable
        // retry budget; the next attempt must start at one, not wrap to zero.
        assert(recovered.ResetRetry(eventId, 400, "operator reset after inspection"));
        assert(recovered.RecordAttempt(eventId, 450, 500, 525));
    }

    {
        EventOutbox recoveredAgain(path);
        const auto pending = recoveredAgain.Pending();
        assert(pending.size() == 1);
        assert(pending.front().retryAttempts == 1);
        assert(pending.front().lastAttemptAtUnixMs == 450);
        assert(pending.front().ackDeadlineUnixMs == 500);
        assert(pending.front().nextAttemptAtUnixMs == 525);
        assert(pending.front().lastError.empty());
    }

    cleanup();
    return 0;
}
