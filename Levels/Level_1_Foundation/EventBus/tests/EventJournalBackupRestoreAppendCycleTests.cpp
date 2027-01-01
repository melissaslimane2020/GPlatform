#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <string_view>
#include <vector>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-backup-restore-cycle-" + std::to_string(stamp));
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

void Verify(EventJournal& journal, const std::vector<std::string_view>& expected) {
    std::size_t visited = 0;
    std::string error;
    assert(journal.Replay([&](const JournalRecord& record) {
        assert(visited < expected.size());
        assert(record.sequence == visited + 1);
        assert(record.type == expected[visited]);
        ++visited;
        return true;
    }, error));
    assert(error.empty());
    assert(visited == expected.size());
    assert(journal.LastSequence() == expected.size());
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "events.journal";
    const auto backupPath = temporary.path / "checkpoint.backup";
    const std::vector<std::string_view> checkpointTypes{"Created", "Updated"};
    const std::vector<std::string_view> extendedTypes{"Created", "Updated", "Deleted"};

    {
        EventJournal journal(journalPath);
        assert(journal.Append("Created", Bytes("initial")));
        assert(journal.Append("Updated", Bytes("checkpoint")));
        Verify(journal, checkpointTypes);

        std::string error = "stale error";
        assert(journal.BackupTo(backupPath, error));
        assert(error.empty());

        // Later appends must not change the already-published backup snapshot.
        assert(journal.Append("Deleted", Bytes("post-checkpoint")));
        Verify(journal, extendedTypes);

        // Restore replaces the live journal with the earlier committed snapshot.
        error = "stale restore error";
        assert(journal.RestoreFrom(backupPath, error));
        assert(error.empty());
        Verify(journal, checkpointTypes);

        // The next append continues from the restored sequence watermark,
        // rather than from the pre-restore tail.
        std::uint64_t sequence = 0;
        assert(journal.Append("Recreated", Bytes("after-restore"), &sequence));
        assert(sequence == 3);
        assert(journal.LastSequence() == 3);
    }

    {
        EventJournal reopened(journalPath);
        const std::vector<std::string_view> finalTypes{
            "Created", "Updated", "Recreated"
        };
        Verify(reopened, finalTypes);
    }

    return 0;
}
