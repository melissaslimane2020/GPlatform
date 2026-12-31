#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;
    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-maintenance-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }
    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

std::vector<std::byte> Bytes(const std::string& value) {
    std::vector<std::byte> result;
    result.reserve(value.size());
    for (unsigned char ch : value) result.push_back(static_cast<std::byte>(ch));
    return result;
}

std::string Text(const std::vector<std::byte>& value) {
    std::string result;
    result.reserve(value.size());
    for (const auto byte : value) result.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    return result;
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "events.journal";
    const auto backupPath = temporary.path / "events.backup";
    const auto invalidBackupPath = temporary.path / "invalid.backup";

    {
        EventJournal journal(journalPath);
        assert(journal.Append("Created", Bytes("one")));
        assert(journal.Append("Updated", Bytes("two")));
        assert(journal.LastSequence() == 2);

        std::string error;
        assert(journal.BackupTo(backupPath, error));
        assert(error.empty());
        assert(std::filesystem::exists(backupPath));

        // Backup publication is non-overwriting and must leave the first
        // snapshot untouched when the destination already exists.
        const auto originalBackupSize = std::filesystem::file_size(backupPath);
        assert(!journal.BackupTo(backupPath, error));
        assert(!error.empty());
        assert(std::filesystem::file_size(backupPath) == originalBackupSize);

        assert(journal.Append("AfterBackup", Bytes("three")));
        assert(journal.LastSequence() == 3);

        // Restore validates the backup before replacing the active journal.
        assert(journal.RestoreFrom(backupPath, error));
        assert(error.empty());
        assert(journal.LastSequence() == 2);

        std::vector<JournalRecord> restored;
        assert(journal.Replay([&](const JournalRecord& record) {
            restored.push_back(record);
            return true;
        }, error));
        assert(restored.size() == 2);
        assert(restored[0].sequence == 1 && restored[0].type == "Created");
        assert(Text(restored[0].payload) == "one");
        assert(restored[1].sequence == 2 && restored[1].type == "Updated");
        assert(Text(restored[1].payload) == "two");

        // A malformed backup must not replace the currently valid journal.
        {
            std::ofstream invalid(invalidBackupPath, std::ios::binary);
            invalid.write("not-a-journal", 13);
        }
        assert(!journal.RestoreFrom(invalidBackupPath, error));
        assert(!error.empty());
        assert(journal.LastSequence() == 2);
        restored.clear();
        assert(journal.Replay([&](const JournalRecord& record) {
            restored.push_back(record);
            return true;
        }, error));
        assert(restored.size() == 2);
        assert(Text(restored.back().payload) == "two");

        // Rewrite compacts an explicitly supplied ordered snapshot and
        // reconstructs contiguous journal sequences from one.
        std::vector<JournalRecord> compacted{
            JournalRecord{0, "SnapshotA", Bytes("alpha")},
            JournalRecord{0, "SnapshotB", Bytes("beta")}
        };
        assert(journal.Rewrite(compacted, error));
        assert(error.empty());
        assert(journal.LastSequence() == 2);
        restored.clear();
        assert(journal.Replay([&](const JournalRecord& record) {
            restored.push_back(record);
            return true;
        }, error));
        assert(restored.size() == 2);
        assert(restored[0].sequence == 1 && restored[0].type == "SnapshotA");
        assert(Text(restored[0].payload) == "alpha");
        assert(restored[1].sequence == 2 && restored[1].type == "SnapshotB");
        assert(Text(restored[1].payload) == "beta");

        // Invalid rewrite input is rejected without destroying the active
        // journal or changing its sequence.
        std::vector<JournalRecord> invalidSnapshot{
            JournalRecord{0, "", Bytes("invalid")}
        };
        assert(!journal.Rewrite(invalidSnapshot, error));
        assert(!error.empty());
        assert(journal.LastSequence() == 2);
        restored.clear();
        assert(journal.Replay([&](const JournalRecord& record) {
            restored.push_back(record);
            return true;
        }, error));
        assert(restored.size() == 2);
        assert(restored.front().type == "SnapshotA");
    }

    // The restored/re-written journal remains readable after releasing and
    // reacquiring the process-wide journal lease.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 2);
        std::string error;
        std::size_t count = 0;
        assert(reopened.Replay([&](const JournalRecord&) {
            ++count;
            return true;
        }, error));
        assert(count == 2);
    }
}
