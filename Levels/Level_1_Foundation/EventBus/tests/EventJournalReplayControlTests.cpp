#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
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
            ("gplatform-event-journal-replay-control-" + std::to_string(stamp));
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
    const auto journalPath = temporary.path / "replay.journal";

    {
        EventJournal journal(journalPath);
        assert(journal.Append("First", Bytes("a")));
        assert(journal.Append("Second", Bytes(std::string(32, 'b'))));
        assert(journal.Append("Third", Bytes(std::string(8, 'c'))));
        assert(journal.LastSequence() == 3);

        // Returning false from the visitor is an intentional early stop, not
        // a replay failure. The stopping record is delivered exactly once.
        std::string error;
        std::size_t visited = 0;
        assert(journal.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == visited);
            if (visited == 1) assert(record.type == "First");
            if (visited == 2) {
                assert(record.type == "Second");
                return false;
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 2);
        assert(journal.LastReplayPeakBufferedBytes() ==
            std::string("Second").size() + 32);

        // A later replay is independent of the previous visitor's stop.
        visited = 0;
        assert(journal.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == visited);
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 3);
        assert(journal.LastReplayPeakBufferedBytes() ==
            std::string("Second").size() + 32);

        // An empty visitor is rejected and reports a deterministic error.
        assert(!journal.Replay({}, error));
        assert(error == "Replay visitor is empty");
    }

    // Early termination must not alter persisted records or sequence state.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 3);
        std::string error;
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord&) {
            ++visited;
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 3);
    }

    // An intentional stop before a damaged later record succeeds, while a
    // complete replay must continue far enough to detect that record's CRC.
    {
        const auto damagedPath = temporary.path / "early-stop-before-corruption.journal";
        {
            EventJournal journal(damagedPath);
            assert(journal.Append("First", Bytes("a")));
            assert(journal.Append("Second", Bytes("payload")));
        }

        // The second payload begins after the first 24-byte header, its type
        // and payload, then the second 24-byte header and type.
        constexpr std::streamoff secondPayloadOffset =
            24 + 5 + 1 + 24 + 6;
        {
            std::fstream file(damagedPath, std::ios::binary | std::ios::in | std::ios::out);
            assert(file.is_open());
            file.seekg(secondPayloadOffset);
            char byte = 0;
            file.read(&byte, 1);
            assert(file.gcount() == 1);
            byte = static_cast<char>(byte ^ 0x01);
            file.seekp(secondPayloadOffset);
            file.write(&byte, 1);
            file.flush();
            assert(static_cast<bool>(file));
        }

        EventJournal journal(damagedPath);
        std::string error;
        std::size_t visited = 0;
        assert(journal.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == 1);
            assert(record.type == "First");
            return false;
        }, error));
        assert(error.empty());
        assert(visited == 1);

        visited = 0;
        assert(!journal.Replay([&](const JournalRecord&) {
            ++visited;
            return true;
        }, error));
        assert(error == "Journal checksum mismatch (corruption is not auto-repaired)");
        assert(visited == 1);
    }

    return 0;
}
