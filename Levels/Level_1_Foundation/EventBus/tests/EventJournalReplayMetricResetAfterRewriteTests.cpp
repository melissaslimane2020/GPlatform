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
            ("gplatform-event-journal-replay-metric-reset-" + std::to_string(stamp));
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
    const auto journalPath = temporary.path / "metric-reset.journal";
    EventJournal journal(journalPath);

    assert(journal.Append("LargeRecord", Bytes(std::string(128, 'x'))));
    assert(journal.Append("Small", Bytes("y")));
    assert(journal.LastSequence() == 2);

    std::string error;
    std::size_t visited = 0;
    assert(journal.Replay([&](const JournalRecord& record) {
        ++visited;
        assert(record.sequence == visited);
        return true;
    }, error));
    assert(error.empty());
    assert(visited == 2);
    assert(journal.LastReplayPeakBufferedBytes() ==
        std::string("LargeRecord").size() + 128);

    // Rewriting to an empty snapshot changes the journal from a non-empty
    // replay history to a valid zero-record history. A subsequent Replay
    // must publish this invocation's zero-byte peak, not retain the previous
    // invocation's larger measurement.
    assert(journal.Rewrite({}, error));
    assert(error.empty());
    assert(journal.LastSequence() == 0);

    visited = 0;
    error = "stale diagnostic";
    assert(journal.Replay([&](const JournalRecord&) {
        ++visited;
        return true;
    }, error));
    assert(error.empty());
    assert(visited == 0);
    assert(journal.LastReplayPeakBufferedBytes() == 0);
    assert(journal.LastSequence() == 0);

    // The empty rewrite is a real new journal state: appends restart at
    // sequence one and the next replay reports only the new record's bytes.
    std::uint64_t sequence = 99;
    assert(journal.Append("AfterRewrite", Bytes("fresh"), &sequence));
    assert(sequence == 1);
    assert(journal.LastSequence() == 1);

    visited = 0;
    assert(journal.Replay([&](const JournalRecord& record) {
        ++visited;
        assert(record.sequence == 1);
        assert(record.type == "AfterRewrite");
        assert(record.payload == Bytes("fresh"));
        return true;
    }, error));
    assert(error.empty());
    assert(visited == 1);
    assert(journal.LastReplayPeakBufferedBytes() ==
        std::string("AfterRewrite").size() + Bytes("fresh").size());

    return 0;
}
