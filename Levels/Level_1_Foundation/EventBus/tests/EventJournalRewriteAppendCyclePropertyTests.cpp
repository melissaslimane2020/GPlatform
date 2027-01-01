#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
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
            ("gplatform-event-journal-rewrite-cycle-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

struct ExpectedRecord {
    std::string type;
    std::vector<std::byte> payload;
};

ExpectedRecord MakeRecord(std::size_t cycle, std::size_t index) {
    ExpectedRecord record;
    record.type = "Cycle" + std::to_string(cycle) + "Record" + std::to_string(index);
    const auto length = (cycle * 97u + index * 53u) % 2049u;
    record.payload.reserve(length);
    std::uint32_t state = static_cast<std::uint32_t>(
        0x9E3779B9u ^ (cycle * 0x85EBCA6Bu) ^ (index * 0xC2B2AE35u));
    for (std::size_t byteIndex = 0; byteIndex < length; ++byteIndex) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        record.payload.push_back(static_cast<std::byte>(state & 0xFFu));
    }
    return record;
}

void Verify(EventJournal& journal, const std::vector<ExpectedRecord>& expected) {
    std::size_t visited = 0;
    std::string error = "stale error";
    assert(journal.Replay([&](const JournalRecord& actual) {
        assert(visited < expected.size());
        assert(actual.sequence == visited + 1);
        assert(actual.type == expected[visited].type);
        assert(actual.payload == expected[visited].payload);
        ++visited;
        return true;
    }, error));
    assert(error.empty());
    assert(visited == expected.size());
    assert(journal.LastSequence() == expected.size());
}
}

int main() {
    TemporaryDirectory temporary;
    const auto path = temporary.path / "rewrite-append-cycles.journal";
    std::vector<ExpectedRecord> expected;

    // Repeatedly append a deterministic batch, compact it using deliberately
    // non-contiguous input sequence values, then reopen and append again.
    // This checks that Rewrite preserves logical order and that the next
    // durable append continues from the compacted sequence watermark.
    for (std::size_t cycle = 0; cycle < 6; ++cycle) {
        const auto first = expected.size();
        for (std::size_t index = 0; index < 19 + cycle * 7; ++index) {
            expected.push_back(MakeRecord(cycle, index));
        }

        {
            EventJournal journal(path);
            assert(journal.LastSequence() == first);
            for (std::size_t index = first; index < expected.size(); ++index) {
                std::uint64_t sequence = 0;
                assert(journal.Append(expected[index].type, expected[index].payload, &sequence));
                assert(sequence == index + 1);
            }
            Verify(journal, expected);

            std::vector<JournalRecord> snapshot;
            snapshot.reserve(expected.size());
            for (std::size_t index = 0; index < expected.size(); ++index) {
                snapshot.push_back({
                    100000u + static_cast<std::uint64_t>(cycle * 1000u + index * 3u),
                    expected[index].type,
                    expected[index].payload
                });
            }
            std::string error;
            assert(journal.Rewrite(snapshot, error));
            assert(error.empty());
            Verify(journal, expected);
        }

        // A fresh object proves that both compaction and the sequence
        // continuation contract survive destruction and reconstruction.
        {
            EventJournal reopened(path);
            Verify(reopened, expected);
        }
    }

    return 0;
}
