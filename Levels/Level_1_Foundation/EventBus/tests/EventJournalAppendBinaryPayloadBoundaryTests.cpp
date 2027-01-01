#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <cstddef>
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
            ("gplatform-event-journal-binary-payload-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

std::vector<std::byte> MakeBinaryPayload() {
    std::vector<std::byte> payload;
    payload.reserve(4096);
    for (unsigned int repetition = 0; repetition < 16; ++repetition) {
        for (unsigned int value = 0; value <= 255; ++value) {
            payload.push_back(static_cast<std::byte>(value));
        }
    }
    return payload;
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "binary-payload.journal";
    const auto expected = MakeBinaryPayload();

    {
        EventJournal journal(journalPath);
        std::uint64_t firstSequence = 99;
        assert(journal.AppendDetailed("BinaryPayload", expected, &firstSequence) ==
            JournalAppendStatus::Committed);
        assert(firstSequence == 1);

        // Empty payloads are valid records and must not disturb binary payload
        // framing or sequence continuity.
        std::uint64_t secondSequence = 0;
        assert(journal.AppendDetailed("EmptyPayload", {}, &secondSequence) ==
            JournalAppendStatus::Committed);
        assert(secondSequence == 2);
    }

    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 2);

        std::string error;
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            if (visited == 1) {
                assert(record.sequence == 1);
                assert(record.type == "BinaryPayload");
                assert(record.payload == expected);
            } else {
                assert(visited == 2);
                assert(record.sequence == 2);
                assert(record.type == "EmptyPayload");
                assert(record.payload.empty());
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 2);
    }

    return 0;
}
