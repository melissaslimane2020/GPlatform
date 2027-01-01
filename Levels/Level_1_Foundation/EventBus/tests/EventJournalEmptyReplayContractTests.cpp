#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <string>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-empty-replay-" + std::to_string(stamp));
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
    const auto journalPath = temporary.path / "empty.journal";

    {
        EventJournal journal(journalPath);
        assert(journal.LastSequence() == 0);

        // An empty journal is a valid replay source: it succeeds, clears stale
        // caller diagnostics, invokes no visitor, and reports no buffered data.
        std::string error = "stale diagnostic";
        std::size_t visited = 0;
        assert(journal.Replay([&](const JournalRecord&) {
            ++visited;
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 0);
        assert(journal.LastReplayPeakBufferedBytes() == 0);
        assert(journal.LastSequence() == 0);

        // An empty visitor remains an argument error even when there are no
        // records to scan; the failure must not mutate journal state.
        error = "another stale diagnostic";
        assert(!journal.Replay({}, error));
        assert(error == "Replay visitor is empty");
        assert(journal.LastReplayPeakBufferedBytes() == 0);
        assert(journal.LastSequence() == 0);
    }

    // Reopening an empty journal preserves the same zero-record replay
    // contract rather than depending on in-memory constructor state.
    {
        EventJournal reopened(journalPath);
        std::string error = "stale after reopen";
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord&) {
            ++visited;
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 0);
        assert(reopened.LastReplayPeakBufferedBytes() == 0);
        assert(reopened.LastSequence() == 0);
    }

    return 0;
}
