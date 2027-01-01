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
            ("gplatform-event-journal-restore-missing-source-" + std::to_string(stamp));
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
        const auto filename = entry.path().filename().string();
        assert(filename.find(".restore.") == std::string::npos);
    }
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "active.journal";
    const auto missingBackupPath = temporary.path / "not-created.backup";
    std::vector<std::byte> originalBytes;

    {
        EventJournal journal(journalPath);
        assert(journal.Append("Baseline", Bytes("preserve-active-history")));
        assert(journal.LastSequence() == 1);
        originalBytes = ReadBytes(journalPath);

        std::string error = "stale error";
        assert(!journal.RestoreFrom(missingBackupPath, error));
        assert(!error.empty());
        assert(!std::filesystem::exists(missingBackupPath));
        assert(ReadBytes(journalPath) == originalBytes);
        assert(journal.LastSequence() == 1);
        AssertNoRestoreStagingFiles(temporary.path);

        std::size_t visited = 0;
        assert(journal.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == 1);
            assert(record.type == "Baseline");
            assert(record.payload == Bytes("preserve-active-history"));
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 1);

        // A missing restore source is an operation failure, not a journal
        // health transition: subsequent appends must remain available.
        std::uint64_t sequence = 0;
        assert(journal.Append("AfterMissingRestore", Bytes("still-healthy"), &sequence));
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
                assert(record.payload == Bytes("preserve-active-history"));
            } else {
                assert(record.sequence == 2);
                assert(record.type == "AfterMissingRestore");
                assert(record.payload == Bytes("still-healthy"));
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 2);
    }

    AssertNoRestoreStagingFiles(temporary.path);
    return 0;
}
