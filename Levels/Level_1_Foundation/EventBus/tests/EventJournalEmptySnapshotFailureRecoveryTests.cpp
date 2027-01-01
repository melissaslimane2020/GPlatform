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
            ("gplatform-event-journal-empty-recovery-" + std::to_string(stamp));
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
    const auto activePath = temporary.path / "active.journal";
    const auto emptySourcePath = temporary.path / "empty-source.journal";
    const auto emptyBackupPath = temporary.path / "empty.backup";

    // Publish a valid empty snapshot independently of the active journal.
    {
        EventJournal emptySource(emptySourcePath);
        std::string error;
        assert(emptySource.BackupTo(emptyBackupPath, error));
        assert(error.empty());
        assert(std::filesystem::exists(emptyBackupPath));
        assert(std::filesystem::file_size(emptyBackupPath) == 0);
    }
    const auto emptyBackupBytes = ReadBytes(emptyBackupPath);

    // A valid empty restore must also recover an instance whose append
    // durability became uncertain, not only a healthy populated instance.
    // Keep the fault disabled while establishing the durable baseline.
    // Arm it only for the following append whose durability is under test.
    bool injectUncertainDurability = false;
    {
        EventJournal journal(activePath, [&](JournalFaultPoint point) {
            if (point == JournalFaultPoint::AfterWriteBeforeFlush &&
                injectUncertainDurability) {
                injectUncertainDurability = false;
                return true;
            }
            return false;
        });

        assert(journal.Append("BeforeUncertainAppend", Bytes("baseline")));
        assert(journal.LastSequence() == 1);

        injectUncertainDurability = true;
        assert(journal.AppendDetailed("UncertainAppend", Bytes("untrusted")) ==
            JournalAppendStatus::DurabilityUncertain);
        assert(journal.LastSequence() == 2);

        assert(journal.AppendDetailed("BlockedWhileUnhealthy", Bytes("blocked")) ==
            JournalAppendStatus::DurabilityUncertain);
        assert(journal.LastSequence() == 2);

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
        assert(std::filesystem::file_size(activePath) == 0);

        std::uint64_t sequence = 77;
        assert(journal.Append("FirstAfterEmptyRecovery", Bytes("healthy"), &sequence));
        assert(sequence == 1);
        assert(journal.LastSequence() == 1);
    }

    // The first post-recovery append is durable and the empty backup remains
    // byte-for-byte unchanged after the journal lock is reacquired.
    {
        EventJournal reopened(activePath);
        assert(reopened.LastSequence() == 1);

        std::string error;
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == 1);
            assert(record.type == "FirstAfterEmptyRecovery");
            assert(record.payload == Bytes("healthy"));
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 1);
    }

    assert(ReadBytes(emptyBackupPath) == emptyBackupBytes);
    return 0;
}
