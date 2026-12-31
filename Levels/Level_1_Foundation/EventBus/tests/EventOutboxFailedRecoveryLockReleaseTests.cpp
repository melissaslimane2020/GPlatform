#include <GPlatform/Events/EventJournal.hpp>
#include <GPlatform/Events/EventOutbox.hpp>

#include <cassert>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

using namespace GPlatform::Events;

namespace {
std::filesystem::path UniqueJournalPath()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
        ("gplatform-outbox-failed-recovery-lock-release-" + std::to_string(nonce) + ".journal");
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

    // The journal framing is valid, but its OutboxPut payload is deliberately
    // malformed. EventJournal can open it; EventOutbox recovery must reject it.
    {
        EventJournal journal(path);
        const std::vector<std::byte> malformedPayload{std::byte{0xFF}};
        assert(journal.Append("OutboxPut", malformedPayload));
    }

    bool rejectedCorruptOutbox = false;
    try {
        EventOutbox invalid(path);
    } catch (const std::runtime_error&) {
        rejectedCorruptOutbox = true;
    }
    assert(rejectedCorruptOutbox);

    // A failed EventOutbox constructor must release its EventJournal OS lease.
    // Replacing the corrupt journal and reopening the same path must therefore
    // succeed instead of reporting a stale process-lock owner.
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
