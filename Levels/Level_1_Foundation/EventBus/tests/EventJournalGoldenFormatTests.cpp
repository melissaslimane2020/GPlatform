#include <GPlatform/Events/EventJournal.hpp>

#include <array>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-golden-format-" + std::to_string(stamp));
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
    const auto journalPath = temporary.path / "golden.journal";

    // A newly created empty journal has no synthetic header or footer.
    {
        EventJournal journal(journalPath);
        assert(ReadBytes(journalPath).empty());

        const std::array<std::byte, 1> payload{std::byte{'B'}};
        assert(journal.Append("A", payload));
        assert(journal.LastSequence() == 1);
    }

    // Version-1 golden record:
    // magic, version, type length, payload length, sequence, CRC-32,
    // followed by the exact type and payload bytes. CRC-32 covers the
    // little-endian sequence followed by type and payload.
    const std::vector<unsigned char> expected{
        0x47, 0x50, 0x45, 0x4a, // magic 0x4A455047
        0x01, 0x00,             // format version 1
        0x01, 0x00,             // one-byte type
        0x01, 0x00, 0x00, 0x00, // one-byte payload
        0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // sequence 1
        0xb0, 0x5d, 0xf8, 0x7d, // CRC-32 = 0x7DF85DB0
        0x41, 0x42              // type "A", payload "B"
    };
    assert(ReadBytes(journalPath) == expected);

    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 1);

        std::string error = "stale diagnostic";
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == 1);
            assert(record.type == "A");
            assert(record.payload.size() == 1);
            assert(record.payload.front() == std::byte{'B'});
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 1);
        assert(ReadBytes(journalPath) == expected);
    }

    return 0;
}
