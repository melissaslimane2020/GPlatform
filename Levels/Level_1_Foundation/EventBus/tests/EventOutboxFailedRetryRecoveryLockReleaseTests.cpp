#include <GPlatform/Events/EventJournal.hpp>
#include <GPlatform/Events/EventOutbox.hpp>

#include <cassert>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

using namespace GPlatform::Events;

namespace {
std::filesystem::path UniqueJournalPath()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
        ("gplatform-outbox-failed-retry-recovery-lock-release-" +
         std::to_string(nonce) + ".journal");
}

void RemoveJournalArtifacts(const std::filesystem::path& path)
{
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    auto lockPath = path;
    lockPath += ".lock";
    std::filesystem::remove(lockPath, ignored);
}
}

int main()
{
    const auto path = UniqueJournalPath();
    constexpr EventId eventId{0xFA17ED};

    // Start with a valid pending event so recovery reaches the retry record.
    {
        EventOutbox outbox(path);
        OutboxEvent event;
        event.id = eventId;
        event.type = "outbox.failed-retry-recovery-lock-release";
        assert(outbox.Append(std::move(event)));
    }

    // Corrupt only the retry-state payload. The journal framing remains valid,
    // so EventOutbox must reject the invalid retry record during replay.
    {
        EventJournal journal(path);
        const std::vector<std::byte> malformedRetryPayload{std::byte{0xFF}};
        assert(journal.Append("OutboxRetry", malformedRetryPayload));
    }

    bool rejectedCorruptRetryState = false;
    try {
        EventOutbox invalid(path);
    } catch (const std::runtime_error&) {
        rejectedCorruptRetryState = true;
    }
    assert(rejectedCorruptRetryState);

    // A failed retry-state recovery must release the journal's process lease.
    // Replacing the damaged journal and reopening the same path must succeed.
    std::error_code removeError;
    assert(std::filesystem::remove(path, removeError));
    assert(!removeError);

    {
        EventOutbox recovered(path);
        assert(recovered.Size() == 0);
        assert(recovered.Pending().empty());
    }

    RemoveJournalArtifacts(path);
    return 0;
}
