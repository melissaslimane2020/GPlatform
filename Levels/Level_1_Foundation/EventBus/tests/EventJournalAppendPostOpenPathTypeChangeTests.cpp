#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <cstddef>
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
            ("gplatform-event-journal-append-post-open-path-type-change-" + std::to_string(stamp));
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
    const auto journalPath = temporary.path / "append-path-type-change.journal";
    EventJournal journal(journalPath);

    const auto firstPayload = Bytes("first-durable-record");
    const auto secondPayload = Bytes("second-durable-record");
    std::uint64_t firstSequence = 0;
    assert(journal.Append("First", firstPayload, &firstSequence));
    assert(firstSequence == 1);
    const auto original = ReadFile(journalPath);

    // Replacing the open journal path with a directory must fail append
    // preflight without publishing a sequence or changing cached state.
    std::error_code filesystemError;
    assert(std::filesystem::remove(journalPath, filesystemError));
    assert(!filesystemError);
    assert(std::filesystem::create_directory(journalPath, filesystemError));
    assert(!filesystemError);

    std::uint64_t rejectedSequence = 73;
    assert(journal.AppendDetailed("Rejected", secondPayload, &rejectedSequence) ==
        JournalAppendStatus::NotCommitted);
    assert(journal.LastAppendStatus() == JournalAppendStatus::NotCommitted);
    assert(rejectedSequence == 73);
    assert(journal.LastSequence() == 1);
    assert(std::filesystem::is_directory(journalPath));

    // Restoring the original bytes must allow the same object to continue
    // from the previously committed sequence without a gap or corruption.
    assert(std::filesystem::remove(journalPath, filesystemError));
    assert(!filesystemError);
    WriteFile(journalPath, original);

    std::uint64_t secondSequence = 0;
    assert(journal.Append("Second", secondPayload, &secondSequence));
    assert(secondSequence == 2);
    assert(journal.LastSequence() == 2);

    std::size_t visited = 0;
    std::string error = "must be cleared";
    assert(journal.Replay([&](const JournalRecord& record) {
        ++visited;
        assert(record.sequence == visited);
        if (visited == 1) {
            assert(record.type == "First");
            assert(record.payload == firstPayload);
        } else {
            assert(visited == 2);
            assert(record.type == "Second");
            assert(record.payload == secondPayload);
        }
        return true;
    }, error));
    assert(error.empty());
    assert(visited == 2);
    assert(journal.LastSequence() == 2);

    return 0;
}
