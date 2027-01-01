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
            ("gplatform-event-journal-post-open-path-type-change-" + std::to_string(stamp));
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
    const auto journalPath = temporary.path / "path-type-change.journal";
    EventJournal journal(journalPath);

    assert(journal.Append("Original", Bytes("durable")));
    const auto original = ReadFile(journalPath);
    assert(journal.LastSequence() == 1);

    // Replace the previously valid regular file with a directory. Replay
    // must report the filesystem error instead of treating an unreadable
    // backing path as an empty journal.
    std::error_code filesystemError;
    assert(std::filesystem::remove(journalPath, filesystemError));
    assert(!filesystemError);
    assert(std::filesystem::create_directory(journalPath, filesystemError));
    assert(!filesystemError);
    assert(std::filesystem::is_directory(journalPath));

    std::size_t visited = 0;
    std::string error = "stale diagnostic";
    assert(!journal.Replay([&](const JournalRecord&) {
        ++visited;
        return true;
    }, error));
    assert(!error.empty());
    assert(error != "stale diagnostic");
    assert(visited == 0);
    assert(journal.LastReplayPeakBufferedBytes() == 0);
    assert(journal.LastSequence() == 1);
    assert(std::filesystem::is_directory(journalPath));

    // Restore the original bytes at the same path and verify that a failed
    // replay observation did not poison the journal object's cached state.
    assert(std::filesystem::remove(journalPath, filesystemError));
    assert(!filesystemError);
    WriteFile(journalPath, original);

    error = "must be cleared";
    assert(journal.Replay([&](const JournalRecord& record) {
        ++visited;
        assert(record.sequence == 1);
        assert(record.type == "Original");
        assert(record.payload == Bytes("durable"));
        return true;
    }, error));
    assert(error.empty());
    assert(visited == 1);
    assert(journal.LastReplayPeakBufferedBytes() ==
        std::string("Original").size() + Bytes("durable").size());
    assert(journal.LastSequence() == 1);
    assert(ReadFile(journalPath) == original);

    return 0;
}
