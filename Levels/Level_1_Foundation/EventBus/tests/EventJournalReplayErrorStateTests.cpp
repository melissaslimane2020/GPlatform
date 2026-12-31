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
            ("gplatform-event-journal-replay-error-state-" + std::to_string(stamp));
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
    const auto journalPath = temporary.path / "replay-error-state.journal";

    {
        EventJournal journal(journalPath);
        assert(journal.Append("First", Bytes("one")));
        assert(journal.Append("Second", Bytes("two")));

        // Successful full replay must clear an error left by an earlier call.
        std::string error = "stale error from previous operation";
        std::size_t visited = 0;
        assert(journal.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == visited);
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 2);
        assert(journal.LastReplayPeakBufferedBytes() > 0);

        // Intentional early termination is also a successful replay and must
        // not leak a previous diagnostic into the caller's result.
        error = "another stale diagnostic";
        visited = 0;
        assert(journal.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == 1);
            return false;
        }, error));
        assert(error.empty());
        assert(visited == 1);

        // A real replay failure still replaces stale text with its own cause.
        error = "stale diagnostic";
        assert(!journal.Replay({}, error));
        assert(error == "Replay visitor is empty");
        // A rejected replay is still the most recent attempt: do not expose
        // the previous successful replay's peak-buffer metric as its result.
        assert(journal.LastReplayPeakBufferedBytes() == 0);
    }

    {
        EventJournal reopened(journalPath);
        std::string error = "must be cleared";
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == visited);
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 2);
    }

    return 0;
}
