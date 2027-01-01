#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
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
            ("gplatform-event-journal-post-open-tail-truncation-" + std::to_string(stamp));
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
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "post-open-tail-truncation.journal";
    EventJournal journal(journalPath);

    assert(journal.Append("First", Bytes("one")));
    assert(journal.Append("Second", Bytes("two")));
    assert(journal.LastSequence() == 2);

    const auto original = ReadFile(journalPath);
    constexpr std::size_t headerBytes = 24;
    constexpr std::size_t firstRecordBytes = headerBytes + 5 + 3;
    constexpr std::size_t secondRecordBytes = headerBytes + 6 + 3;
    assert(original.size() == firstRecordBytes + secondRecordBytes);

    // Remove part of the second record's header after construction. Replay
    // must detect the incomplete tail rather than silently treating the
    // already-open journal as a valid one-record history.
    WriteFile(journalPath, std::vector<char>(
        original.begin(), original.begin() + static_cast<std::ptrdiff_t>(firstRecordBytes + 7)));

    std::size_t visited = 0;
    std::string error = "stale diagnostic";
    assert(!journal.Replay([&](const JournalRecord& record) {
        ++visited;
        assert(record.sequence == 1);
        assert(record.type == "First");
        assert(record.payload == Bytes("one"));
        return true;
    }, error));
    assert(error == "Incomplete final journal header");
    assert(visited == 1);
    assert(journal.LastReplayPeakBufferedBytes() == std::string("First").size() + 3);
    assert(journal.LastSequence() == 2);
    assert(std::filesystem::file_size(journalPath) == firstRecordBytes + 7);

    // A complete header with a truncated payload is a distinct tail shape.
    // It must also fail without delivering the incomplete record.
    WriteFile(journalPath, std::vector<char>(
        original.begin(), original.end() - 1));
    visited = 0;
    error = "another stale diagnostic";
    assert(!journal.Replay([&](const JournalRecord& record) {
        ++visited;
        assert(record.sequence == 1);
        assert(record.type == "First");
        return true;
    }, error));
    assert(error == "Incomplete final journal record");
    assert(visited == 1);
    assert(journal.LastReplayPeakBufferedBytes() == std::string("First").size() + 3);
    assert(journal.LastSequence() == 2);
    assert(std::filesystem::file_size(journalPath) == original.size() - 1);

    // Replay is observational: it must not repair or rewrite externally
    // truncated bytes. Restoring the original bytes makes the same object
    // replayable again without reopening or changing its cached sequence.
    WriteFile(journalPath, original);
    visited = 0;
    error = "must be cleared";
    assert(journal.Replay([&](const JournalRecord& record) {
        ++visited;
        assert(record.sequence == visited);
        if (visited == 1) {
            assert(record.type == "First");
            assert(record.payload == Bytes("one"));
        } else {
            assert(record.type == "Second");
            assert(record.payload == Bytes("two"));
        }
        return true;
    }, error));
    assert(error.empty());
    assert(visited == 2);
    assert(journal.LastReplayPeakBufferedBytes() == std::string("Second").size() + 3);
    assert(journal.LastSequence() == 2);
    assert(ReadFile(journalPath) == original);

    return 0;
}
