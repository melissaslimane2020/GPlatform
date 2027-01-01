#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-sequence-publication-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "sequence-publication.journal";
    std::uint64_t publishedSequence = 41;

    {
        EventJournal journal(journalPath, [](JournalFaultPoint point) {
            return point == JournalFaultPoint::BeforeWrite;
        });

        // A rejected append has no committed sequence to publish.
        assert(journal.AppendDetailed("Rejected", {}, &publishedSequence) ==
            JournalAppendStatus::NotCommitted);
        assert(publishedSequence == 41);
        assert(journal.LastSequence() == 0);
        assert(journal.LastAppendStatus() == JournalAppendStatus::NotCommitted);
    }

    {
        // The complete record may be visible after a failed durability barrier,
        // but the caller must not mistake an uncertain append for a commit.
        EventJournal journal(journalPath, [](JournalFaultPoint point) {
            return point == JournalFaultPoint::AfterWriteBeforeFlush;
        });

        assert(journal.AppendDetailed("Uncertain", {}, &publishedSequence) ==
            JournalAppendStatus::DurabilityUncertain);
        assert(publishedSequence == 41);
        assert(journal.LastSequence() == 1);
        assert(journal.LastAppendStatus() == JournalAppendStatus::DurabilityUncertain);

        // An uncertain journal is fail-closed until it is reopened and scanned.
        assert(journal.AppendDetailed("MustNotPublish", {}, &publishedSequence) ==
            JournalAppendStatus::DurabilityUncertain);
        assert(publishedSequence == 41);
        assert(journal.LastSequence() == 1);
    }

    {
        // Reopening resolves the durable sequence from the on-disk record.
        EventJournal recovered(journalPath);
        assert(recovered.LastSequence() == 1);

        assert(recovered.AppendDetailed("Committed", {}, &publishedSequence) ==
            JournalAppendStatus::Committed);
        assert(publishedSequence == 2);
        assert(recovered.LastSequence() == 2);
        assert(recovered.LastAppendStatus() == JournalAppendStatus::Committed);
    }

    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 2);

        std::size_t visited = 0;
        std::string error;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == visited);
            if (visited == 1) {
                assert(record.type == "Uncertain");
                assert(record.payload.empty());
            } else {
                assert(record.sequence == 2);
                assert(record.type == "Committed");
                assert(record.payload.empty());
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 2);
    }

    return 0;
}
