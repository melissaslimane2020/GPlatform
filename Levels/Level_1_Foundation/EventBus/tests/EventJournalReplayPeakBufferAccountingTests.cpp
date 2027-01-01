#include <GPlatform/Events/EventJournal.hpp>

#include <algorithm>
#include <iostream>
#include <stdexcept>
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
void Check(bool condition, const char* expression, int line) {
    if (!condition) {
        throw std::runtime_error(
            "EventJournalReplayPeakBufferAccountingTests failed at line " + std::to_string(line) + ": " + expression);
    }
}
#define CHECK(condition) Check(static_cast<bool>(condition), #condition, __LINE__)

}

int main() {
    try {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "peak-buffer.journal";

    {
        EventJournal journal(journalPath);
        std::string error = "stale diagnostic";
        std::size_t visited = 0;

        // An empty journal has no parser-owned record buffers.
        CHECK(journal.Replay([](const JournalRecord&) { return true; }, error));
        CHECK(error.empty());
        CHECK(journal.LastReplayPeakBufferedBytes() == 0);

        CHECK(journal.Append("A", Bytes("x")));       // 1 + 1 bytes
        CHECK(journal.Append("Medium", Bytes("123"))); // 6 + 3 bytes
        CHECK(journal.Append("Max", Bytes("123456789"))); // 3 + 9 bytes

        // The metric is the maximum type+payload buffer for one record,
        // not the sum of all records and not the largest payload alone.
        visited = 0;
        CHECK(journal.Replay([&](const JournalRecord& record) {
            ++visited;
            CHECK(record.sequence == visited);
            return true;
        }, error));
        CHECK(error.empty());
        CHECK(visited == 3);
        CHECK(journal.LastReplayPeakBufferedBytes() == 12);

        // A deliberate early stop accounts only for records actually visited.
        visited = 0;
        CHECK(journal.Replay([&](const JournalRecord& record) {
            ++visited;
            CHECK(record.sequence == 1);
            return false;
        }, error));
        CHECK(error.empty());
        CHECK(visited == 1);
        CHECK(journal.LastReplayPeakBufferedBytes() == 2);

        // A subsequent empty visitor is a failed call and must reset the
        // previous non-zero peak rather than exposing stale metrics.
        CHECK(!journal.Replay({}, error));
        CHECK(error == "Replay visitor is empty");
        CHECK(journal.LastReplayPeakBufferedBytes() == 0);
        CHECK(journal.LastSequence() == 3);
    }

    // Reopening and replaying must reproduce the same peak from durable data.
    {
        EventJournal reopened(journalPath);
        std::string error;
        std::size_t visited = 0;
        CHECK(reopened.Replay([&](const JournalRecord&) {
            ++visited;
            return true;
        }, error));
        CHECK(error.empty());
        CHECK(visited == 3);
        CHECK(reopened.LastReplayPeakBufferedBytes() == 12);
    }

    return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
