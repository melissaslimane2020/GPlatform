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
            ("gplatform-event-journal-lifecycle-" + std::to_string(stamp));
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

struct ExpectedRecord {
    std::string type;
    std::vector<std::byte> payload;
};

void Verify(
    EventJournal& journal,
    const std::vector<ExpectedRecord>& expected,
    std::uint64_t expectedSequence) {
    assert(journal.LastSequence() == expectedSequence);

    std::size_t visited = 0;
    std::string error = "stale error";
    assert(journal.Replay([&](const JournalRecord& actual) {
        assert(visited < expected.size());
        const auto& wanted = expected[visited];
        assert(actual.sequence == visited + 1);
        assert(actual.type == wanted.type);
        assert(actual.payload == wanted.payload);
        ++visited;
        return true;
    }, error));
    assert(error.empty());
    assert(visited == expected.size());
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "lifecycle.journal";
    const auto backupPath = temporary.path / "pre-compaction.backup";

    const ExpectedRecord first{"First", Bytes("alpha")};
    const ExpectedRecord second{"Second", Bytes("beta")};
    const ExpectedRecord third{"Third", Bytes("gamma")};
    const ExpectedRecord compacted{"Compacted", Bytes("retained-state")};
    const ExpectedRecord afterRewrite{"AfterRewrite", Bytes("live-only")};
    const ExpectedRecord afterRestore{"AfterRestore", Bytes("restored-branch")};

    std::vector<std::byte> publishedBackup;

    {
        EventJournal journal(journalPath);
        assert(journal.Append(first.type, first.payload));
        assert(journal.Append(second.type, second.payload));
        assert(journal.Append(third.type, third.payload));
        Verify(journal, {first, second, third}, 3);

        // Capture a durable recovery point before changing the live history.
        std::string error;
        assert(journal.BackupTo(backupPath, error));
        assert(error.empty());
        publishedBackup = ReadBytes(backupPath);
        assert(!publishedBackup.empty());

        // Compaction replaces the logical history and resets its sequence
        // watermark; the following append must continue from that watermark.
        const std::vector<JournalRecord> compactedSnapshot{
            JournalRecord{91, compacted.type, compacted.payload}
        };
        assert(journal.Rewrite(compactedSnapshot, error));
        assert(error.empty());
        Verify(journal, {compacted}, 1);

        std::uint64_t sequence = 0;
        assert(journal.Append(afterRewrite.type, afterRewrite.payload, &sequence));
        assert(sequence == 2);
        Verify(journal, {compacted, afterRewrite}, 2);

        // Restoring the earlier snapshot must discard the compacted branch,
        // restore its original sequence watermark, and preserve the backup.
        assert(journal.RestoreFrom(backupPath, error));
        assert(error.empty());
        Verify(journal, {first, second, third}, 3);
        assert(ReadBytes(backupPath) == publishedBackup);

        assert(journal.Append(afterRestore.type, afterRestore.payload, &sequence));
        assert(sequence == 4);
        Verify(journal, {first, second, third, afterRestore}, 4);
        assert(ReadBytes(backupPath) == publishedBackup);
    }

    // Reacquiring the process lock and reconstructing the journal must retain
    // the restored history plus its post-restore append exactly once.
    {
        EventJournal reopened(journalPath);
        Verify(reopened, {first, second, third, afterRestore}, 4);
        assert(ReadBytes(backupPath) == publishedBackup);
    }

    // The published backup remains independently replayable and unchanged.
    {
        EventJournal backupView(backupPath);
        Verify(backupView, {first, second, third}, 3);
    }

    return 0;
}
