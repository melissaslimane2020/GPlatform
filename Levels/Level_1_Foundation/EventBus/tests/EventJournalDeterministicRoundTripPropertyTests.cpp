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
            ("gplatform-event-journal-roundtrip-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

std::uint32_t Next(std::uint32_t& state) {
    // Fixed-seed xorshift32: deterministic across platforms and test runs.
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

struct ExpectedRecord {
    std::string type;
    std::vector<std::byte> payload;
};

std::vector<ExpectedRecord> MakeRecords() {
    std::uint32_t state = 0x6D2B79F5u;
    std::vector<ExpectedRecord> records;
    records.reserve(257);

    // Include explicit empty and boundary-shaped records alongside varied
    // binary payloads (including embedded zero and high-bit bytes).
    records.push_back({"EmptyPayload", {}});
    records.push_back({"OneByte", {std::byte{0}}});
    records.push_back({"BinaryHeaderLike", {
        std::byte{0x47}, std::byte{0x50}, std::byte{0x45}, std::byte{0x4A},
        std::byte{0x01}, std::byte{0x00}, std::byte{0xFF}, std::byte{0x80}}});

    for (std::size_t index = 0; index < 254; ++index) {
        const auto typeLength = 1u + (Next(state) % 31u);
        const auto payloadLength = Next(state) % 4097u;
        ExpectedRecord record;
        record.type.reserve(typeLength);
        for (std::uint32_t i = 0; i < typeLength; ++i) {
            record.type.push_back(static_cast<char>('A' + (Next(state) % 26u)));
        }
        record.payload.reserve(payloadLength);
        for (std::uint32_t i = 0; i < payloadLength; ++i) {
            record.payload.push_back(static_cast<std::byte>(Next(state) & 0xFFu));
        }
        records.push_back(std::move(record));
    }
    return records;
}

void VerifyReplay(EventJournal& journal, const std::vector<ExpectedRecord>& expected) {
    std::size_t visited = 0;
    std::string error = "stale error";
    assert(journal.Replay([&](const JournalRecord& actual) {
        assert(visited < expected.size());
        const auto& wanted = expected[visited];
        assert(actual.sequence == visited + 1);
        assert(actual.type == wanted.type);
        assert(actual.payload == wanted.payload);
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
    const auto journalPath = temporary.path / "deterministic-roundtrip.journal";
    const auto expected = MakeRecords();

    {
        EventJournal journal(journalPath);
        for (const auto& record : expected) {
            assert(journal.Append(record.type, record.payload));
        }
        assert(journal.LastSequence() == expected.size());
        VerifyReplay(journal, expected);
    }

    // Reopen from durable bytes and verify exact binary equality, not merely
    // record counts or checksums.
    {
        EventJournal reopened(journalPath);
        VerifyReplay(reopened, expected);

        // Rewrite must preserve the ordered logical stream while assigning
        // the canonical contiguous sequence numbers used by replay.
        std::vector<JournalRecord> snapshot;
        snapshot.reserve(expected.size());
        for (std::size_t index = 0; index < expected.size(); ++index) {
            snapshot.push_back({
                9000u + index,
                expected[index].type,
                expected[index].payload
            });
        }
        std::string error;
        assert(reopened.Rewrite(snapshot, error));
        assert(error.empty());
        VerifyReplay(reopened, expected);
    }

    // A second process-lifetime instance confirms the rewritten snapshot is
    // independently recoverable and remains byte-exact after restart.
    {
        EventJournal recovered(journalPath);
        VerifyReplay(recovered, expected);
    }

    return 0;
}
