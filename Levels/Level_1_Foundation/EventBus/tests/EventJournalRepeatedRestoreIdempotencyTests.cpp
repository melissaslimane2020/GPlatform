#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-repeated-restore-" + std::to_string(stamp));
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

void VerifySnapshot(EventJournal& journal) {
    const std::vector<std::pair<std::string_view, std::string_view>> expected{
        {"Created", "first"},
        {"Updated", "second"}
    };

    std::string error = "stale error";
    std::size_t visited = 0;
    assert(journal.Replay([&](const JournalRecord& record) {
        assert(visited < expected.size());
        assert(record.sequence == visited + 1);
        assert(record.type == expected[visited].first);
        assert(record.payload == Bytes(expected[visited].second));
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
    std::vector<std::byte> checkpointBytes;

    {
        EventJournal journal(journalPath);
        assert(journal.Append("Created", Bytes("first")));
        assert(journal.Append("Updated", Bytes("second")));

        std::string error;
        assert(journal.BackupTo(backupPath, error));
        assert(error.empty());
        checkpointBytes = ReadBytes(backupPath);
        assert(!checkpointBytes.empty());

        // Move the live journal beyond the checkpoint before restoring it.
        assert(journal.Append("Deleted", Bytes("discarded")));
        assert(journal.LastSequence() == 3);

        // Restoring the same immutable checkpoint twice must be idempotent:
        // both restores produce exactly the same journal bytes and watermark.
        error = "stale first restore error";
        assert(journal.RestoreFrom(backupPath, error));
        assert(error.empty());
        const auto firstRestoreBytes = ReadBytes(journalPath);
        assert(firstRestoreBytes == checkpointBytes);
        VerifySnapshot(journal);

        error = "stale second restore error";
        assert(journal.RestoreFrom(backupPath, error));
        assert(error.empty());
        assert(ReadBytes(journalPath) == firstRestoreBytes);
        assert(ReadBytes(backupPath) == checkpointBytes);
        VerifySnapshot(journal);

        // A repeated restore must leave the instance writable from the
        // checkpoint's sequence watermark, not the discarded live tail.
        std::uint64_t sequence = 0;
        assert(journal.Append("AfterRepeatedRestore", Bytes("continued"), &sequence));
        assert(sequence == 3);
        assert(journal.LastSequence() == 3);
    }

    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 3);

        std::string error;
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            if (visited == 1) {
                assert(record.sequence == 1);
                assert(record.type == "Created");
                assert(record.payload == Bytes("first"));
            } else if (visited == 2) {
                assert(record.sequence == 2);
                assert(record.type == "Updated");
                assert(record.payload == Bytes("second"));
            } else {
                assert(record.sequence == 3);
                assert(record.type == "AfterRepeatedRestore");
                assert(record.payload == Bytes("continued"));
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 3);
    }

    // Restoring never consumes, truncates, or otherwise mutates its source.
    assert(ReadBytes(backupPath) == checkpointBytes);
    return 0;
}
