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
            ("gplatform-event-journal-uncertain-recovery-" + std::to_string(stamp));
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

void VerifyPreWriteRejection(const std::filesystem::path& journalPath) {
    EventJournal journal(journalPath, [](JournalFaultPoint point) {
        return point == JournalFaultPoint::BeforeWrite;
    });

    std::uint64_t sequence = 77;
    const auto status = journal.AppendDetailed("RejectedBeforeWrite", Bytes("not-written"), &sequence);
    assert(status == JournalAppendStatus::NotCommitted);
    assert(journal.LastAppendStatus() == JournalAppendStatus::NotCommitted);
    assert(sequence == 77);
    assert(journal.LastSequence() == 0);
    assert(!std::filesystem::exists(journalPath));
}

void VerifyUncertainDurabilityIsRecovered(const std::filesystem::path& journalPath) {
    {
        EventJournal journal(journalPath, [](JournalFaultPoint point) {
            return point == JournalFaultPoint::AfterWriteBeforeFlush;
        });

        std::uint64_t sequence = 77;
        const auto status = journal.AppendDetailed("WrittenButUncertain", Bytes("recover-me"), &sequence);
        assert(status == JournalAppendStatus::DurabilityUncertain);
        assert(journal.LastAppendStatus() == JournalAppendStatus::DurabilityUncertain);
        assert(sequence == 77);
        // The complete record is visible to the journal scanner, but the
        // instance must remain unhealthy after reporting uncertain durability.
        assert(journal.LastSequence() == 1);
        assert(journal.AppendDetailed("MustNotFollowUncertain", Bytes("blocked")) ==
            JournalAppendStatus::DurabilityUncertain);
    }

    const auto uncertainFileBytes = std::filesystem::file_size(journalPath);

    // A fresh owner must validate the on-disk record instead of blindly
    // duplicating it or reusing its sequence after the uncertain result.
    {
        EventJournal reopened(journalPath);
        const auto recovery = reopened.LastRecoveryReport();
        assert(!recovery.repaired);
        assert(recovery.originalBytes == uncertainFileBytes);
        assert(recovery.recoveredBytes == uncertainFileBytes);
        assert(recovery.lastValidSequence == 1);
        assert(recovery.backupPath.empty());
        assert(reopened.LastSequence() == 1);

        std::string error;
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == 1);
            assert(record.type == "WrittenButUncertain");
            assert(record.payload == Bytes("recover-me"));
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 1);

        std::uint64_t nextSequence = 0;
        assert(reopened.Append("AfterUncertainRestart", Bytes("next"), &nextSequence));
        assert(nextSequence == 2);
    }

    // A second restart proves that the post-recovery append is also durable
    // and that recovery does not duplicate or renumber the uncertain record.
    {
        EventJournal reopenedAgain(journalPath);
        assert(!reopenedAgain.LastRecoveryReport().repaired);
        assert(reopenedAgain.LastSequence() == 2);

        std::string error;
        std::size_t visited = 0;
        assert(reopenedAgain.Replay([&](const JournalRecord& record) {
            ++visited;
            if (visited == 1) {
                assert(record.sequence == 1);
                assert(record.type == "WrittenButUncertain");
                assert(record.payload == Bytes("recover-me"));
            } else {
                assert(record.sequence == 2);
                assert(record.type == "AfterUncertainRestart");
                assert(record.payload == Bytes("next"));
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 2);
    }
}
}

int main() {
    TemporaryDirectory temporary;
    VerifyPreWriteRejection(temporary.path / "pre-write-rejection.journal");
    VerifyUncertainDurabilityIsRecovered(temporary.path / "uncertain-durability.journal");
    return 0;
}
