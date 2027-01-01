#include <GPlatform/Events/EventJournal.hpp>

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-maximum-payload-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

std::vector<std::byte> MakePayload(std::size_t size) {
    std::vector<std::byte> payload(size);
    for (std::size_t index = 0; index < size; ++index) {
        payload[index] = static_cast<std::byte>((index * 131u + index / 251u) & 0xffu);
    }
    return payload;
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "maximum-payload.journal";
    const auto maximumSize = static_cast<std::size_t>(EventJournal::MaxRecordPayloadBytes);

    // Keep one extra byte in the same allocation so the accepted maximum and
    // rejected maximum-plus-one cases do not require two large payload buffers.
    const auto oversized = MakePayload(maximumSize + 1);
    const std::span<const std::byte> maximumPayload(oversized.data(), maximumSize);

    {
        EventJournal journal(journalPath);
        std::uint64_t committedSequence = 0;
        assert(journal.AppendDetailed("MaximumPayload", maximumPayload, &committedSequence) ==
            JournalAppendStatus::Committed);
        assert(committedSequence == 1);
        assert(journal.LastSequence() == 1);

        const auto committedSize = std::filesystem::file_size(journalPath);
        std::uint64_t untouchedSequence = 0xBAD5EEDu;
        assert(journal.AppendDetailed("MaximumPlusOne", oversized, &untouchedSequence) ==
            JournalAppendStatus::NotCommitted);
        assert(journal.LastAppendStatus() == JournalAppendStatus::NotCommitted);
        assert(untouchedSequence == 0xBAD5EEDu);
        assert(journal.LastSequence() == 1);
        assert(std::filesystem::file_size(journalPath) == committedSize);
    }

    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 1);

        std::string error;
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(visited == 1);
            assert(record.sequence == 1);
            assert(record.type == "MaximumPayload");
            assert(record.payload.size() == maximumSize);
            assert(std::equal(record.payload.begin(), record.payload.end(), maximumPayload.begin()));
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 1);
    }

    return 0;
}
