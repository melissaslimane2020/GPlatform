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
            ("gplatform-event-journal-backup-contract-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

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

void WriteBytes(const std::filesystem::path& path, std::string_view value) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    assert(output.good());
    output.write(value.data(), static_cast<std::streamsize>(value.size()));
    output.close();
    assert(output.good());
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "events.journal";
    const auto backupPath = temporary.path / "events.backup";

    // An empty, not-yet-created journal has a valid empty backup representation.
    {
        EventJournal journal(journalPath);
        std::string error = "stale error";
        assert(journal.BackupTo(backupPath, error));
        assert(error.empty());
        assert(std::filesystem::exists(backupPath));
        assert(std::filesystem::file_size(backupPath) == 0);
        assert(ReadBytes(backupPath).empty());

        // Backup publication is create-only: an existing destination is never
        // overwritten, and the existing bytes remain untouched.
        WriteBytes(backupPath, "preserve-existing-backup");
        const auto originalDestination = ReadBytes(backupPath);
        error.clear();
        assert(!journal.BackupTo(backupPath, error));
        assert(!error.empty());
        assert(ReadBytes(backupPath) == originalDestination);

        // A journal cannot be backed up onto itself.
        error.clear();
        assert(!journal.BackupTo(journalPath, error));
        assert(!error.empty());
    }

    // A valid non-empty journal is copied byte-for-byte to a new destination.
    const auto populatedBackup = temporary.path / "populated.backup";
    std::vector<std::byte> journalBytes;
    {
        EventJournal journal(journalPath);
        const std::string payload = "durable-payload";
        std::vector<std::byte> bytes;
        for (const unsigned char ch : payload) {
            bytes.push_back(static_cast<std::byte>(ch));
        }
        assert(journal.Append("BackupRecord", bytes));
        journalBytes = ReadBytes(journalPath);

        std::string error;
        assert(journal.BackupTo(populatedBackup, error));
        assert(error.empty());
        assert(ReadBytes(populatedBackup) == journalBytes);
    }

    // A complete-record checksum failure must prevent publishing a backup.
    const auto corruptPath = temporary.path / "corrupt.journal";
    const auto corruptBackup = temporary.path / "corrupt.backup";
    std::filesystem::copy_file(journalPath, corruptPath);
    {
        EventJournal journal(corruptPath);
        {
            std::fstream file(corruptPath, std::ios::binary | std::ios::in | std::ios::out);
            assert(file.good());
            file.seekp(24); // First byte of the event type, covered by the record CRC.
            file.put('X');
            file.flush();
            assert(file.good());
        }
        std::string error;
        assert(!journal.BackupTo(corruptBackup, error));
        assert(!error.empty());
        assert(!std::filesystem::exists(corruptBackup));
    }

    // A failed backup attempt must not mutate the source journal.
    assert(ReadBytes(journalPath) == journalBytes);
    return 0;
}
