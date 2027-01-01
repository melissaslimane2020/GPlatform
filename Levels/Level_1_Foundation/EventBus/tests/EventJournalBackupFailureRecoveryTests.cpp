#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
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
            ("gplatform-event-journal-backup-failure-" + std::to_string(stamp));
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
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "events.journal";
    const auto impossibleParent = temporary.path / "missing-parent";
    const auto failedBackup = impossibleParent / "events.backup";

    std::vector<std::byte> originalJournal;
    {
        EventJournal journal(journalPath);
        assert(journal.Append("Baseline", Bytes("must-survive-backup-failure")));
        assert(journal.LastSequence() == 1);
        originalJournal = ReadBytes(journalPath);

        // A missing parent makes staging fail deterministically without relying
        // on platform-specific permission behavior or privileged-user semantics.
        std::string error = "stale error";
        assert(!journal.BackupTo(failedBackup, error));
        assert(!error.empty());
        assert(!std::filesystem::exists(impossibleParent));
        assert(!std::filesystem::exists(failedBackup));

        // The failed attempt must not alter journal bytes, sequence, or replay.
        assert(ReadBytes(journalPath) == originalJournal);
        assert(journal.LastSequence() == 1);

        std::size_t visited = 0;
        assert(journal.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == 1);
            assert(record.type == "Baseline");
            assert(record.payload == Bytes("must-survive-backup-failure"));
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 1);
    }

    // Reopening proves that the failed backup did not leave a damaged journal
    // or a stale in-process health state behind.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 1);

        const auto successfulBackup = temporary.path / "recovered.backup";
        std::string error;
        assert(reopened.BackupTo(successfulBackup, error));
        assert(error.empty());
        assert(ReadBytes(successfulBackup) == originalJournal);
    }

    // No staging artifact may be left behind by the failed publication.
    for (const auto& entry : std::filesystem::directory_iterator(temporary.path)) {
        const auto name = entry.path().filename().string();
        assert(name.find("events.backup.staging.") != 0);
    }

    return 0;
}
