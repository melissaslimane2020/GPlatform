#include <GPlatform/Events/EventJournal.hpp>

#include <array>
#include <cassert>
#include <chrono>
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
            ("gplatform-event-journal-multi-record-golden-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

std::vector<unsigned char> ReadBytes(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    assert(input.good());
    std::vector<unsigned char> bytes;
    char value = 0;
    while (input.get(value)) {
        bytes.push_back(static_cast<unsigned char>(value));
    }
    assert(input.eof());
    return bytes;
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "multi-record.journal";

    const std::array<std::byte, 3> binaryPayload{
        std::byte{0x00}, std::byte{0xff}, std::byte{'B'}};
    const std::array<std::byte, 3> appendedPayload{
        std::byte{0x80}, std::byte{0x00}, std::byte{0x7f}};

    {
        EventJournal journal(journalPath);
        assert(journal.Append("A", binaryPayload));
        assert(journal.Append("XY", std::span<const std::byte>{}));
        assert(journal.LastSequence() == 2);
    }

    // Two independent version-1 golden records. The first payload contains
    // both NUL and 0xff; the second is empty. The second CRC also proves that
    // sequence 2, rather than a reset sequence, participates in the checksum.
    const std::vector<unsigned char> firstTwoRecords{
        0x47, 0x50, 0x45, 0x4a,
        0x01, 0x00, 0x01, 0x00,
        0x03, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x96, 0x68, 0x2e, 0xc8,
        0x41, 0x00, 0xff, 0x42,

        0x47, 0x50, 0x45, 0x4a,
        0x01, 0x00, 0x02, 0x00,
        0x00, 0x00, 0x00, 0x00,
        0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x47, 0x86, 0xaa, 0x87,
        0x58, 0x59
    };
    assert(ReadBytes(journalPath) == firstTwoRecords);

    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 2);

        std::string error = "stale diagnostic";
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            if (visited == 1) {
                assert(record.sequence == 1);
                assert(record.type == "A");
                assert(record.payload ==
                    std::vector<std::byte>(binaryPayload.begin(), binaryPayload.end()));
            } else {
                assert(record.sequence == 2);
                assert(record.type == "XY");
                assert(record.payload.empty());
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 2);
        assert(ReadBytes(journalPath) == firstTwoRecords);
    }

    // Appending after reopen must continue the on-disk sequence and preserve
    // the existing records. The third record also exercises high-bit and NUL
    // payload bytes in a later record's independently checked CRC.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 2);
        std::uint64_t committedSequence = 0;
        assert(reopened.Append("Z", appendedPayload, &committedSequence));
        assert(committedSequence == 3);
        assert(reopened.LastSequence() == 3);
    }

    const std::vector<unsigned char> expected{
        0x47, 0x50, 0x45, 0x4a,
        0x01, 0x00, 0x01, 0x00,
        0x03, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x96, 0x68, 0x2e, 0xc8,
        0x41, 0x00, 0xff, 0x42,

        0x47, 0x50, 0x45, 0x4a,
        0x01, 0x00, 0x02, 0x00,
        0x00, 0x00, 0x00, 0x00,
        0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x47, 0x86, 0xaa, 0x87,
        0x58, 0x59,

        0x47, 0x50, 0x45, 0x4a,
        0x01, 0x00, 0x01, 0x00,
        0x03, 0x00, 0x00, 0x00,
        0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x74, 0x8c, 0x74, 0x89,
        0x5a, 0x80, 0x00, 0x7f
    };
    assert(ReadBytes(journalPath) == expected);

    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 3);

        std::string error = "stale diagnostic";
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == visited);
            if (visited == 1) {
                assert(record.type == "A");
                assert(record.payload ==
                    std::vector<std::byte>(binaryPayload.begin(), binaryPayload.end()));
            } else if (visited == 2) {
                assert(record.type == "XY");
                assert(record.payload.empty());
            } else {
                assert(record.sequence == 3);
                assert(record.type == "Z");
                assert(record.payload ==
                    std::vector<std::byte>(appendedPayload.begin(), appendedPayload.end()));
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 3);
        assert(ReadBytes(journalPath) == expected);
    }

    return 0;
}
