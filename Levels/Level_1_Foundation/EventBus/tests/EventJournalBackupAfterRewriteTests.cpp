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
            ("gplatform-event-journal-backup-after-rewrite-" + std::to_string(stamp));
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
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "events.journal";
    const auto backupPath = temporary.path / "compacted.backup";

    std::vector<JournalRecord> retained{
        JournalRecord{0, "RetainedA", Bytes("first-retained")},
        JournalRecord{0, "RetainedB", Bytes("second-retained")}
    };

    std::vector<std::byte> backupSnapshot;
    {
        EventJournal journal(journalPath);
        assert(journal.Append("Discarded", Bytes("not-in-compacted-snapshot")));
        assert(journal.Append("RetainedA", Bytes("first-retained")));
        assert(journal.Append("RetainedB", Bytes("second-retained")));
        assert(journal.LastSequence() == 3);

        std::string error;
        assert(journal.Rewrite(retained, error));
        assert(error.empty());
        assert(journal.LastSequence() == 2);

        const auto compactedBytes = ReadBytes(journalPath);
        assert(journal.BackupTo(backupPath, error));
        assert(error.empty());
        backupSnapshot = ReadBytes(backupPath);
        assert(backupSnapshot == compactedBytes);

        // A later append must not mutate the already-published backup snapshot.
        assert(journal.Append("AfterBackup", Bytes("live-journal-only")));
        assert(journal.LastSequence() == 3);
        assert(ReadBytes(backupPath) == backupSnapshot);
    }

    // The backup is independently readable and contains only the compacted
    // records, with the compacted sequence numbers and original payloads.
    {
        EventJournal restoredView(backupPath);
        assert(restoredView.LastSequence() == 2);

        std::string error;
        std::size_t visited = 0;
        assert(restoredView.Replay([&](const JournalRecord& record) {
            ++visited;
            if (visited == 1) {
                assert(record.sequence == 1);
                assert(record.type == "RetainedA");
                assert(record.payload == Bytes("first-retained"));
            } else if (visited == 2) {
                assert(record.sequence == 2);
                assert(record.type == "RetainedB");
                assert(record.payload == Bytes("second-retained"));
            } else {
                assert(false && "Backup contains an unexpected record");
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 2);
    }

    return 0;
}
