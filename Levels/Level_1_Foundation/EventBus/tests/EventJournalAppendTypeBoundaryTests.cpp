#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-type-boundary-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

std::vector<std::byte> Payload() {
    return {std::byte{0x10}, std::byte{0x20}, std::byte{0x30}};
}

std::vector<char> ReadFile(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    assert(input.good());
    std::vector<char> bytes;
    char value = 0;
    while (input.get(value)) {
        bytes.push_back(value);
    }
    assert(input.eof());
    return bytes;
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "type-boundary.journal";
    const std::string maximumEncodedType( UINT16_MAX, 'T');
    const std::string unrepresentableType(static_cast<std::size_t>(UINT16_MAX) + 1, 'U');
    const auto payload = Payload();

    {
        EventJournal journal(journalPath);
        std::uint64_t committedSequence = 0;
        assert(journal.Append(maximumEncodedType, payload, &committedSequence));
        assert(committedSequence == 1);
        assert(journal.LastSequence() == 1);

        const auto committedBytes = ReadFile(journalPath);
        assert(!committedBytes.empty());

        // A type length that cannot be represented by the on-disk uint16
        // header must fail without writing bytes or consuming a sequence.
        std::uint64_t untouchedSequence = 0xfeedu;
        assert(journal.AppendDetailed(unrepresentableType, payload, &untouchedSequence) ==
               JournalAppendStatus::NotCommitted);
        assert(journal.LastAppendStatus() == JournalAppendStatus::NotCommitted);
        assert(untouchedSequence == 0xfeedu);
        assert(journal.LastSequence() == 1);
        assert(ReadFile(journalPath) == committedBytes);

        // Empty event types are invalid for the same non-committing reason.
        assert(journal.AppendDetailed({}, payload, &untouchedSequence) ==
               JournalAppendStatus::NotCommitted);
        assert(untouchedSequence == 0xfeedu);
        assert(journal.LastSequence() == 1);
        assert(ReadFile(journalPath) == committedBytes);
    }

    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 1);
        std::size_t replayed = 0;
        std::string error;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++replayed;
            assert(record.sequence == 1);
            assert(record.type == maximumEncodedType);
            assert(record.type.size() == UINT16_MAX);
            assert(record.payload == payload);
            return true;
        }, error));
        assert(error.empty());
        assert(replayed == 1);
    }

    return 0;
}
