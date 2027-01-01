#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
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
            ("gplatform-event-journal-post-open-oversized-payload-" + std::to_string(stamp));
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
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void WriteFile(const std::filesystem::path& path, const std::vector<char>& bytes) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    assert(output.good());
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    output.flush();
    assert(output.good());
}

void PutLittleEndian(std::vector<char>& bytes, std::size_t offset,
                     std::uint64_t value, unsigned width) {
    assert(offset + width <= bytes.size());
    for (unsigned index = 0; index < width; ++index) {
        bytes[offset + index] =
            static_cast<char>((value >> (index * 8)) & 0xffu);
    }
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "post-open-oversized-payload.journal";
    EventJournal journal(journalPath);

    const auto payload = Bytes("valid");
    assert(journal.Append("Record", payload));
    assert(journal.LastSequence() == 1);
    const auto original = ReadFile(journalPath);
    assert(original.size() >= 24);

    // Payload length is encoded at byte offset 8 in the 24-byte record header.
    // Corrupt it after construction to exercise Replay's independent size guard.
    auto oversized = original;
    PutLittleEndian(oversized, 8,
        static_cast<std::uint64_t>(EventJournal::MaxRecordPayloadBytes) + 1u, 4);
    WriteFile(journalPath, oversized);

    std::size_t visited = 0;
    std::string error = "stale diagnostic";
    assert(!journal.Replay([&](const JournalRecord&) {
        ++visited;
        return true;
    }, error));
    assert(error == "Invalid journal header or record exceeds configured size limit");
    assert(visited == 0);
    assert(journal.LastReplayPeakBufferedBytes() == 0);
    assert(journal.LastSequence() == 1);
    assert(ReadFile(journalPath) == oversized);

    // The rejection is observational: it must not truncate, back up, or poison
    // the already-open object. Restoring the original bytes permits replay.
    WriteFile(journalPath, original);
    visited = 0;
    error = "must be cleared";
    assert(journal.Replay([&](const JournalRecord& record) {
        ++visited;
        assert(record.sequence == 1);
        assert(record.type == "Record");
        assert(record.payload == payload);
        return true;
    }, error));
    assert(error.empty());
    assert(visited == 1);
    assert(journal.LastReplayPeakBufferedBytes() ==
        std::string("Record").size() + payload.size());
    assert(journal.LastSequence() == 1);
    assert(ReadFile(journalPath) == original);

    return 0;
}
