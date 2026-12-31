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
            ("gplatform-event-journal-replay-early-stop-" + std::to_string(stamp));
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
    EventJournal journal(temporary.path / "early-stop.journal");

    const auto firstPayload = Bytes("a");
    const auto secondPayload = Bytes(std::string(48, 'b'));
    const auto thirdPayload = Bytes("last");
    assert(journal.Append("First", firstPayload));
    assert(journal.Append("Second", secondPayload));
    assert(journal.Append("Third", thirdPayload));
    assert(journal.LastSequence() == 3);

    // Returning false from the visitor is a successful, intentional stop.
    // The replay must not visit the suffix, and its metric must describe only
    // records actually parsed before the visitor requested the stop.
    std::size_t visited = 0;
    std::string error;
    assert(journal.Replay([&](const JournalRecord& record) {
        ++visited;
        assert(record.sequence == visited);
        if (visited == 1) {
            assert(record.type == "First");
            assert(record.payload == firstPayload);
        } else {
            assert(record.sequence == 2);
            assert(record.type == "Second");
            assert(record.payload == secondPayload);
            return false;
        }
        return true;
    }, error));
    assert(error.empty());
    assert(visited == 2);
    assert(journal.LastReplayPeakBufferedBytes() ==
        std::string("Second").size() + secondPayload.size());
    assert(journal.LastSequence() == 3);

    // Stopping on the first record must replace the previous replay metric,
    // rather than retaining the larger peak from the earlier invocation.
    visited = 0;
    assert(journal.Replay([&](const JournalRecord& record) {
        ++visited;
        assert(record.sequence == 1);
        assert(record.type == "First");
        return false;
    }, error));
    assert(error.empty());
    assert(visited == 1);
    assert(journal.LastReplayPeakBufferedBytes() ==
        std::string("First").size() + firstPayload.size());

    // A complete replay after early termination must still see the untouched
    // suffix, with contiguous sequences and exact payloads.
    visited = 0;
    assert(journal.Replay([&](const JournalRecord& record) {
        ++visited;
        assert(record.sequence == visited);
        if (visited == 1) {
            assert(record.type == "First");
            assert(record.payload == firstPayload);
        } else if (visited == 2) {
            assert(record.type == "Second");
            assert(record.payload == secondPayload);
        } else {
            assert(record.type == "Third");
            assert(record.payload == thirdPayload);
        }
        return true;
    }, error));
    assert(error.empty());
    assert(visited == 3);
    assert(journal.LastReplayPeakBufferedBytes() ==
        std::string("Second").size() + secondPayload.size());

    // An invalid empty visitor fails before scanning and clears the previous
    // invocation's peak metric.
    assert(!journal.Replay({}, error));
    assert(!error.empty());
    assert(journal.LastReplayPeakBufferedBytes() == 0);
    assert(journal.LastSequence() == 3);
    return 0;
}
