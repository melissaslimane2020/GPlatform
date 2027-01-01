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
            ("gplatform-event-journal-post-open-corruption-" + std::to_string(stamp));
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
    const auto journalPath = temporary.path / "post-open-corruption.journal";
    EventJournal journal(journalPath);

    const auto firstPayload = Bytes("one");
    const auto secondPayload = Bytes("two");
    assert(journal.Append("First", firstPayload));
    assert(journal.Append("Second", secondPayload));
    assert(journal.LastSequence() == 2);

    // Corrupt a complete record after the journal has opened. This bypasses
    // constructor-time validation and verifies that Replay independently
    // checks the on-disk checksum before exposing the damaged record.
    constexpr std::streamoff headerBytes = 24;
    const auto secondPayloadOffset = headerBytes + 5 + 3 + headerBytes + 6;
    char originalByte = 0;
    {
        std::fstream file(journalPath, std::ios::binary | std::ios::in | std::ios::out);
        assert(file);
        file.seekg(secondPayloadOffset);
        file.read(&originalByte, 1);
        assert(file.gcount() == 1);
        file.seekp(secondPayloadOffset);
        const char corruptedByte = static_cast<char>(originalByte ^ 0x01);
        file.write(&corruptedByte, 1);
        file.flush();
        assert(file);
    }

    const auto corruptedSize = std::filesystem::file_size(journalPath);
    std::size_t visited = 0;
    std::string error = "stale diagnostic";
    assert(!journal.Replay([&](const JournalRecord& record) {
        ++visited;
        assert(record.sequence == 1);
        assert(record.type == "First");
        assert(record.payload == firstPayload);
        return true;
    }, error));
    assert(error == "Journal checksum mismatch (corruption is not auto-repaired)");
    assert(visited == 1);
    assert(journal.LastReplayPeakBufferedBytes() ==
        std::string("Second").size() + secondPayload.size());
    assert(journal.LastSequence() == 2);
    assert(std::filesystem::file_size(journalPath) == corruptedSize);

    // Repairing the externally changed byte restores replay without reopening
    // the object; a failed read must not poison its in-memory journal state.
    {
        std::fstream file(journalPath, std::ios::binary | std::ios::in | std::ios::out);
        assert(file);
        file.seekp(secondPayloadOffset);
        file.write(&originalByte, 1);
        file.flush();
        assert(file);
    }

    visited = 0;
    error = "must be cleared";
    assert(journal.Replay([&](const JournalRecord& record) {
        ++visited;
        assert(record.sequence == visited);
        if (visited == 1) {
            assert(record.type == "First");
            assert(record.payload == firstPayload);
        } else {
            assert(record.type == "Second");
            assert(record.payload == secondPayload);
        }
        return true;
    }, error));
    assert(error.empty());
    assert(visited == 2);
    assert(journal.LastSequence() == 2);
    return 0;
}
