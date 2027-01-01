#include <GPlatform/Events/EventJournal.hpp>

#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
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

void Check(bool condition, const char* expression, int line) {
    if (!condition) {
        throw std::runtime_error(
            "EventJournalEmptyReplayContractTests failed at line " +
            std::to_string(line) + ": " + expression);
    }
}
#define CHECK(condition) Check(static_cast<bool>(condition), #condition, __LINE__)
}

int main() {
    try {
        TemporaryDirectory temporary;
        const auto journalPath = temporary.path / "empty.journal";

        {
            EventJournal journal(journalPath);
            CHECK(std::filesystem::exists(journalPath));
            CHECK(journal.LastSequence() == 0);

            // An empty journal is a valid replay source: it succeeds, clears stale
            // caller diagnostics, invokes no visitor, and reports no buffered data.
            std::string error = "stale diagnostic";
            std::size_t visited = 0;
            CHECK(journal.Replay([&](const JournalRecord&) {
                ++visited;
                return true;
            }, error));
            CHECK(error.empty());
            CHECK(visited == 0);
            CHECK(journal.LastReplayPeakBufferedBytes() == 0);
            CHECK(journal.LastSequence() == 0);

            // An empty visitor remains an argument error even when there are no
            // records to scan; the failure must not mutate journal state.
            error = "another stale diagnostic";
            CHECK(!journal.Replay({}, error));
            CHECK(error == "Replay visitor is empty");
            CHECK(journal.LastReplayPeakBufferedBytes() == 0);
            CHECK(journal.LastSequence() == 0);
        }

        // Reopening an empty journal preserves the same zero-record replay
        // contract rather than depending on in-memory constructor state.
        {
            EventJournal reopened(journalPath);
            std::string error = "stale after reopen";
            std::size_t visited = 0;
            CHECK(reopened.Replay([&](const JournalRecord&) {
                ++visited;
                return true;
            }, error));
            CHECK(error.empty());
            CHECK(visited == 0);
            CHECK(reopened.LastReplayPeakBufferedBytes() == 0);
            CHECK(reopened.LastSequence() == 0);
        }

        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
