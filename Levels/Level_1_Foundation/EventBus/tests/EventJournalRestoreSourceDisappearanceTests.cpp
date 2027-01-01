#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-restore-source-disappears-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

std::vector<std::byte> Bytes(std::string_view value) {
    std::vector<std::byte> result;
    result.reserve(value.size());
    for (const unsigned char ch : value) {
        result.push_back(static_cast<std::byte>(ch));
    }
    return result;
}

std::vector<std::byte> ReadBytes(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    assert(input.good());

    std::vector<std::byte> result;
    char value = 0;
    while (input.get(value)) {
        result.push_back(static_cast<std::byte>(static_cast<unsigned char>(value)));
    }
    assert(input.eof());
    return result;
}

void AssertSnapshot(EventJournal& journal, std::uint64_t expectedSequence,
                    std::string_view expectedType, std::string_view expectedPayload) {
    assert(journal.LastSequence() == expectedSequence);

    std::string error = "stale replay error";
    std::size_t visited = 0;
    assert(journal.Replay([&](const JournalRecord& record) {
        ++visited;
        assert(record.sequence == expectedSequence);
        assert(record.type == expectedType);
        assert(record.payload == Bytes(expectedPayload));
        return true;
    }, error));
    assert(error.empty());
    assert(visited == 1);
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "events.journal";
    const auto backupPath = temporary.path / "recovery.backup";

    {
        EventJournal journal(journalPath);
        assert(journal.Append("Checkpoint", Bytes("known-good")));
        std::string error;
        assert(journal.BackupTo(backupPath, error));
        assert(error.empty());

        assert(journal.Append("LiveTail", Bytes("discard-on-restore")));
        assert(journal.LastSequence() == 2);

        // A successful restore establishes a usable state independent of the
        // continued availability of its source backup.
        assert(journal.RestoreFrom(backupPath, error));
        assert(error.empty());
        AssertSnapshot(journal, 1, "Checkpoint", "known-good");

        const auto restoredBytes = ReadBytes(journalPath);
        assert(!restoredBytes.empty());
        std::filesystem::remove(backupPath);
        assert(!std::filesystem::exists(backupPath));

        // A later restore from the now-missing source must be rejected without
        // changing the already-restored journal or poisoning its live instance.
        error = "stale missing-source error";
        assert(!journal.RestoreFrom(backupPath, error));
        assert(!error.empty());
        assert(ReadBytes(journalPath) == restoredBytes);
        AssertSnapshot(journal, 1, "Checkpoint", "known-good");

        std::uint64_t sequence = 0;
        assert(journal.Append("AfterMissingRestore", Bytes("still-writable"), &sequence));
        assert(sequence == 2);
        assert(journal.LastSequence() == 2);
    }

    // Reopen verifies the rejected restore did not damage persisted state and
    // the subsequent append was committed with the correct sequence.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 2);

        std::string error;
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            if (visited == 1) {
                assert(record.sequence == 1);
                assert(record.type == "Checkpoint");
                assert(record.payload == Bytes("known-good"));
            } else {
                assert(record.sequence == 2);
                assert(record.type == "AfterMissingRestore");
                assert(record.payload == Bytes("still-writable"));
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 2);
    }

    return 0;
}
