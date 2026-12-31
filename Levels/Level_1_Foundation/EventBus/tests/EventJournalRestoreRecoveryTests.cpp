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
            ("gplatform-event-journal-restore-recovery-" + std::to_string(stamp));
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
    const auto backupPath = temporary.path / "known-good.backup";
    std::vector<std::byte> knownGoodBackup;

    // Establish a durable recovery point containing exactly one record.
    {
        EventJournal journal(journalPath);
        assert(journal.Append("Baseline", Bytes("stable")));
        assert(journal.LastSequence() == 1);

        std::string error;
        assert(journal.BackupTo(backupPath, error));
        assert(error.empty());
        knownGoodBackup = ReadBytes(backupPath);
        assert(!knownGoodBackup.empty());
    }

    // Force an uncertain append, which poisons this journal instance and
    // prevents further writes until an explicit recovery operation succeeds.
    bool injectUncertainDurability = true;
    {
        EventJournal journal(journalPath, [&](JournalFaultPoint point) {
            if (point == JournalFaultPoint::AfterWriteBeforeFlush &&
                injectUncertainDurability) {
                injectUncertainDurability = false;
                return true;
            }
            return false;
        });

        assert(journal.AppendDetailed("Interrupted", Bytes("not-trusted")) ==
            JournalAppendStatus::DurabilityUncertain);
        assert(journal.LastSequence() == 2);
        assert(journal.AppendDetailed("MustRemainBlocked", Bytes("blocked")) ==
            JournalAppendStatus::DurabilityUncertain);

        // RestoreFrom is the explicit recovery boundary: it must atomically
        // replace the uncertain journal, reset the sequence to the snapshot,
        // and make the instance healthy enough to accept new records.
        std::string error;
        assert(journal.RestoreFrom(backupPath, error));
        assert(error.empty());
        assert(journal.LastSequence() == 1);

        std::size_t visited = 0;
        assert(journal.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == 1);
            assert(record.type == "Baseline");
            assert(record.payload == Bytes("stable"));
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 1);

        std::uint64_t sequence = 0;
        assert(journal.Append("AfterRestore", Bytes("recovered"), &sequence));
        assert(sequence == 2);
        assert(journal.LastSequence() == 2);
    }

    // The restored state and the first post-recovery append must both survive
    // release/reacquisition of the process lock.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 2);

        std::string error;
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            if (visited == 1) {
                assert(record.sequence == 1);
                assert(record.type == "Baseline");
                assert(record.payload == Bytes("stable"));
            } else {
                assert(record.sequence == 2);
                assert(record.type == "AfterRestore");
                assert(record.payload == Bytes("recovered"));
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 2);
    }

    // Recovery must leave the separately published known-good backup byte
    // for byte unchanged, not merely preserve its file size.
    assert(ReadBytes(backupPath) == knownGoodBackup);

    return 0;
}
