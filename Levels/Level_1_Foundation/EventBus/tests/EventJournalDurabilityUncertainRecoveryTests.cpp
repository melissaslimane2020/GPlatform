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

    // A fresh owner must validate the on-disk record instead of blindly
    // duplicating it or reusing its sequence after the uncertain result.
    EventJournal reopened(journalPath);
    assert(!reopened.LastRecoveryReport().repaired);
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
}

int main() {
    TemporaryDirectory temporary;
    VerifyPreWriteRejection(temporary.path / "pre-write-rejection.journal");
    VerifyUncertainDurabilityIsRecovered(temporary.path / "uncertain-durability.journal");
    return 0;
}
