#include <GPlatform/Events/EventJournal.hpp>

#include <algorithm>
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
            ("gplatform-event-journal-replay-peak-" + std::to_string(stamp));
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
    const auto journalPath = temporary.path / "peak-buffer.journal";

    {
        EventJournal journal(journalPath);
        std::string error = "stale diagnostic";
        std::size_t visited = 0;

        // An empty journal has no parser-owned record buffers.
        assert(journal.Replay([](const JournalRecord&) { return true; }, error));
        assert(error.empty());
        assert(journal.LastReplayPeakBufferedBytes() == 0);

        assert(journal.Append("A", Bytes("x")));       // 1 + 1 bytes
        assert(journal.Append("Medium", Bytes("123"))); // 6 + 3 bytes
        assert(journal.Append("Max", Bytes("123456789"))); // 3 + 9 bytes

        // The metric is the maximum type+payload buffer for one record,
        // not the sum of all records and not the largest payload alone.
        visited = 0;
        assert(journal.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == visited);
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 3);
        assert(journal.LastReplayPeakBufferedBytes() == 12);

        // A deliberate early stop accounts only for records actually visited.
        visited = 0;
        assert(journal.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == 1);
            return false;
        }, error));
        assert(error.empty());
        assert(visited == 1);
        assert(journal.LastReplayPeakBufferedBytes() == 2);

        // A subsequent empty visitor is a failed call and must reset the
        // previous non-zero peak rather than exposing stale metrics.
        assert(!journal.Replay({}, error));
        assert(error == "Replay visitor is empty");
        assert(journal.LastReplayPeakBufferedBytes() == 0);
        assert(journal.LastSequence() == 3);
    }

    // Reopening and replaying must reproduce the same peak from durable data.
    {
        EventJournal reopened(journalPath);
        std::string error;
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord&) {
            ++visited;
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 3);
        assert(reopened.LastReplayPeakBufferedBytes() == 12);
    }

    return 0;
}
