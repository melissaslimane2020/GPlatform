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
            ("gplatform-event-journal-post-open-missing-file-" + std::to_string(stamp));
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
    const auto journalPath = temporary.path / "post-open-missing-file.journal";
    EventJournal journal(journalPath);

    assert(journal.Append("First", Bytes("one")));
    assert(journal.Append("Second", Bytes("two")));
    assert(journal.LastSequence() == 2);
    const auto original = ReadFile(journalPath);

    // A journal that was valid when opened must not silently replay as an
    // empty journal if another actor removes its backing file afterwards.
    std::error_code removeError;
    assert(std::filesystem::remove(journalPath, removeError));
    assert(!removeError);
    assert(!std::filesystem::exists(journalPath));

    std::size_t visited = 0;
    std::string error = "stale diagnostic";
    assert(!journal.Replay([&](const JournalRecord&) {
        ++visited;
        return true;
    }, error));
    assert(error == "Journal file disappeared after opening");
    assert(visited == 0);
    assert(journal.LastReplayPeakBufferedBytes() == 0);
    assert(journal.LastSequence() == 2);
    assert(!std::filesystem::exists(journalPath));

    // Recreating the exact durable contents restores replay on the same
    // object; the failed observation must not poison its cached state.
    WriteFile(journalPath, original);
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
    assert(journal.LastReplayPeakBufferedBytes() ==
        std::string("Second").size() + Bytes("two").size());
    assert(journal.LastSequence() == 2);
    assert(ReadFile(journalPath) == original);

    return 0;
}
