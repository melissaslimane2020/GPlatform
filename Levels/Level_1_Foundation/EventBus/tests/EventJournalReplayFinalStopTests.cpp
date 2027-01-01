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
            ("gplatform-event-journal-replay-final-stop-" + std::to_string(stamp));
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
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "final-stop.journal";

    {
        EventJournal journal(journalPath);
        assert(journal.Append("First", Bytes("one")));
        assert(journal.Append("Second", Bytes("two")));
        assert(journal.Append("Final", Bytes("three")));
        assert(journal.LastSequence() == 3);

        // A visitor stop on the final available record is still an intentional
        // successful stop. The final record is delivered once, and no error is
        // reported merely because the visitor returned false.
        std::string error = "stale error";
        std::size_t visited = 0;
        assert(journal.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == visited);
            if (visited == 1) {
                assert(record.type == "First");
            } else if (visited == 2) {
                assert(record.type == "Second");
            } else {
                assert(record.type == "Final");
                assert(record.payload == Bytes("three"));
                return false;
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 3);
        assert(journal.LastSequence() == 3);
        assert(journal.LastReplayPeakBufferedBytes() ==
            std::string("Final").size() + Bytes("three").size());

        // The stop must not consume or hide the final record from a subsequent
        // replay; a complete replay still observes all three records.
        visited = 0;
        assert(journal.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == visited);
            if (visited == 3) {
                assert(record.type == "Final");
                assert(record.payload == Bytes("three"));
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 3);
    }

    // Reopen verifies that the visitor's final-record stop was read-only.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 3);
        std::string error;
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == visited);
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 3);
    }

    return 0;
}
