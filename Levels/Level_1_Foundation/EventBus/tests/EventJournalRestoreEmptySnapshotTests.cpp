#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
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
            ("gplatform-event-journal-empty-restore-" + std::to_string(stamp));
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
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "active.journal";
    const auto emptyBackupPath = temporary.path / "empty.backup";

    // An empty journal is a valid snapshot and must be represented by an
    // existing, zero-byte backup rather than a missing file.
    {
        EventJournal emptySource(temporary.path / "empty-source.journal");
        std::string error = "stale error";
        assert(emptySource.BackupTo(emptyBackupPath, error));
        assert(error.empty());
        assert(std::filesystem::exists(emptyBackupPath));
        assert(std::filesystem::file_size(emptyBackupPath) == 0);
    }

    // Restoring that snapshot over a populated journal must clear its prior
    // sequence and records, without changing the independent backup.
    {
        EventJournal journal(journalPath);
        assert(journal.Append("BeforeEmptyRestore", Bytes("discarded")));
        assert(journal.LastSequence() == 1);

        std::string error;
        assert(journal.RestoreFrom(emptyBackupPath, error));
        assert(error.empty());
        assert(journal.LastSequence() == 0);

        std::size_t visited = 0;
        assert(journal.Replay([&](const JournalRecord&) {
            ++visited;
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 0);
        assert(std::filesystem::file_size(journalPath) == 0);
        assert(std::filesystem::file_size(emptyBackupPath) == 0);

        std::uint64_t sequence = 99;
        assert(journal.Append("AfterEmptyRestore", Bytes("fresh"), &sequence));
        assert(sequence == 1);
        assert(journal.LastSequence() == 1);
    }

    // The reset and first post-restore append must remain durable after the
    // process lock is released and reacquired.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 1);

        std::string error;
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == 1);
            assert(record.type == "AfterEmptyRestore");
            assert(record.payload == Bytes("fresh"));
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 1);
    }

    assert(std::filesystem::file_size(emptyBackupPath) == 0);
    return 0;
}
