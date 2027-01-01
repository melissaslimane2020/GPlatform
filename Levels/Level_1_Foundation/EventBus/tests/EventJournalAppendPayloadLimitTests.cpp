#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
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
            ("gplatform-event-journal-append-payload-limit-" + std::to_string(stamp));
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

std::vector<char> ReadFile(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    assert(input.good());
    std::vector<char> result;
    char value = 0;
    while (input.get(value)) {
        result.push_back(value);
    }
    assert(input.eof());
    return result;
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "append-payload-limit.journal";
    const auto baselinePayload = Bytes("baseline");

    {
        EventJournal journal(journalPath);
        std::uint64_t baselineSequence = 0;
        assert(journal.Append("Baseline", baselinePayload, &baselineSequence));
        assert(baselineSequence == 1);
        assert(journal.LastSequence() == 1);
        const auto baselineBytes = ReadFile(journalPath);

        // Append must reject a payload one byte above the public on-disk
        // limit before opening the file or consuming the next sequence.
        const std::vector<std::byte> oversizedPayload(
            static_cast<std::size_t>(EventJournal::MaxRecordPayloadBytes) + 1,
            std::byte{0xA5});
        std::uint64_t untouchedSequence = 0xC0FFEEu;
        assert(journal.AppendDetailed("Oversized", oversizedPayload, &untouchedSequence) ==
            JournalAppendStatus::NotCommitted);
        assert(journal.LastAppendStatus() == JournalAppendStatus::NotCommitted);
        assert(untouchedSequence == 0xC0FFEEu);
        assert(journal.LastSequence() == 1);
        assert(ReadFile(journalPath) == baselineBytes);

        // Rejecting the oversized input must not poison the journal; a valid
        // subsequent append is committed at the next contiguous sequence.
        std::uint64_t nextSequence = 0;
        const auto nextPayload = Bytes("after-rejection");
        assert(journal.Append("AfterRejection", nextPayload, &nextSequence));
        assert(nextSequence == 2);
        assert(journal.LastSequence() == 2);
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
                assert(record.type == "Baseline");
                assert(record.payload == baselinePayload);
            } else {
                assert(record.sequence == 2);
                assert(record.type == "AfterRejection");
                assert(record.payload == Bytes("after-rejection"));
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 2);
    }

    return 0;
}
