#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-restore-source-type-" + std::to_string(stamp));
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

std::vector<std::byte> ReadBytes(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    assert(input.good());

    std::vector<std::byte> result;
    char value = 0;
    while (input.get(value)) {
        result.push_back(static_cast<std::byte>(static_cast<unsigned char>(value)));
    }
    assert(input.eof());
    return result;
}

void AssertNoRestoreStagingFiles(const std::filesystem::path& directory) {
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        assert(entry.path().filename().string().find(".restore.") == std::string::npos);
    }
}

void AssertBaseline(EventJournal& journal,
                    const std::vector<std::byte>& expectedBytes) {
    assert(ReadBytes(journal.Path()) == expectedBytes);
    assert(journal.LastSequence() == 1);

    std::string error = "stale";
    std::size_t visited = 0;
    assert(journal.Replay([&](const JournalRecord& record) {
        ++visited;
        assert(record.sequence == 1);
        assert(record.type == "Baseline");
        assert(record.payload == Bytes("keep-active-journal"));
        return true;
    }, error));
    assert(error.empty());
    assert(visited == 1);
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "active.journal";
    const auto directorySource = temporary.path / "directory-is-not-a-backup";
    std::filesystem::create_directory(directorySource);
    std::ofstream(directorySource / "unrelated.txt") << "not a journal";

    std::vector<std::byte> originalBytes;
    {
        EventJournal journal(journalPath);
        assert(journal.Append("Baseline", Bytes("keep-active-journal")));
        originalBytes = ReadBytes(journalPath);
        assert(!originalBytes.empty());

        // An empty source path and the active journal itself are never valid
        // restore inputs; neither may replace or truncate the active journal.
        std::string error = "stale";
        assert(!journal.RestoreFrom(std::filesystem::path{}, error));
        assert(!error.empty());
        AssertBaseline(journal, originalBytes);

        error = "stale";
        assert(!journal.RestoreFrom(journal.Path(), error));
        assert(!error.empty());
        AssertBaseline(journal, originalBytes);

        // A directory is an existing path but not a readable journal file.
        // Reject it without creating a restore staging file or changing state.
        error = "stale";
        assert(!journal.RestoreFrom(directorySource, error));
        assert(!error.empty());
        AssertBaseline(journal, originalBytes);
        AssertNoRestoreStagingFiles(temporary.path);

        // All validation failures are non-poisoning operation failures.
        std::uint64_t sequence = 0;
        assert(journal.Append("AfterInvalidSources", Bytes("still-usable"), &sequence));
        assert(sequence == 2);
        assert(journal.LastSequence() == 2);
        AssertNoRestoreStagingFiles(temporary.path);
    }

    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 2);

        std::string error;
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            if (visited == 1) {
                assert(record.sequence == 1);
                assert(record.type == "Baseline");
                assert(record.payload == Bytes("keep-active-journal"));
            } else {
                assert(record.sequence == 2);
                assert(record.type == "AfterInvalidSources");
                assert(record.payload == Bytes("still-usable"));
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 2);
    }

    AssertNoRestoreStagingFiles(temporary.path);
    return 0;
}
