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
            ("gplatform-event-journal-restore-rejection-" + std::to_string(stamp));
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

void AssertOriginalJournal(EventJournal& journal,
                           const std::vector<std::byte>& originalBytes) {
    assert(ReadBytes(journal.Path()) == originalBytes);
    assert(journal.LastSequence() == 2);

    std::string error;
    std::size_t visited = 0;
    assert(journal.Replay([&](const JournalRecord& record) {
        ++visited;
        if (visited == 1) {
            assert(record.sequence == 1);
            assert(record.type == "BaselineA");
            assert(record.payload == Bytes("alpha"));
        } else {
            assert(record.sequence == 2);
            assert(record.type == "BaselineB");
            assert(record.payload == Bytes("beta"));
        }
        return true;
    }, error));
    assert(error.empty());
    assert(visited == 2);
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "active.journal";
    const auto validBackupPath = temporary.path / "valid.backup";
    const auto corruptBackupPath = temporary.path / "checksum-corrupt.backup";
    const auto truncatedBackupPath = temporary.path / "truncated.backup";

    std::vector<std::byte> originalJournalBytes;
    std::vector<std::byte> corruptBackupBytes;
    std::vector<std::byte> truncatedBackupBytes;

    {
        EventJournal journal(journalPath);
        assert(journal.Append("BaselineA", Bytes("alpha")));
        assert(journal.Append("BaselineB", Bytes("beta")));
        assert(journal.LastSequence() == 2);

        std::string error;
        assert(journal.BackupTo(validBackupPath, error));
        assert(error.empty());
        originalJournalBytes = ReadBytes(journalPath);
        assert(!originalJournalBytes.empty());
    }

    // A complete record with a modified type byte must fail its checksum.
    assert(std::filesystem::copy_file(validBackupPath, corruptBackupPath));
    {
        std::fstream file(corruptBackupPath,
                          std::ios::binary | std::ios::in | std::ios::out);
        assert(file.good());
        file.seekp(24);
        file.put('X');
        file.flush();
        assert(file.good());
    }
    corruptBackupBytes = ReadBytes(corruptBackupPath);
    assert(corruptBackupBytes != ReadBytes(validBackupPath));

    // An incomplete final record is also an invalid restore source.
    assert(std::filesystem::copy_file(validBackupPath, truncatedBackupPath));
    const auto validBackupSize = std::filesystem::file_size(truncatedBackupPath);
    assert(validBackupSize > 1);
    std::filesystem::resize_file(truncatedBackupPath, validBackupSize - 1);
    truncatedBackupBytes = ReadBytes(truncatedBackupPath);

    {
        EventJournal journal(journalPath);

        std::string error;
        assert(!journal.RestoreFrom(corruptBackupPath, error));
        assert(!error.empty());
        AssertOriginalJournal(journal, originalJournalBytes);
        assert(ReadBytes(corruptBackupPath) == corruptBackupBytes);

        error.clear();
        assert(!journal.RestoreFrom(truncatedBackupPath, error));
        assert(!error.empty());
        AssertOriginalJournal(journal, originalJournalBytes);
        assert(ReadBytes(truncatedBackupPath) == truncatedBackupBytes);

        // Rejected restore attempts must not poison the active journal.
        std::uint64_t sequence = 0;
        assert(journal.Append("AfterRejectedRestore", Bytes("still-healthy"), &sequence));
        assert(sequence == 3);
        assert(journal.LastSequence() == 3);
    }

    // The original records and the subsequent append remain durable after
    // releasing and reacquiring the journal's process lock.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 3);

        std::string error;
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            if (visited == 1) {
                assert(record.sequence == 1);
                assert(record.type == "BaselineA");
                assert(record.payload == Bytes("alpha"));
            } else if (visited == 2) {
                assert(record.sequence == 2);
                assert(record.type == "BaselineB");
                assert(record.payload == Bytes("beta"));
            } else {
                assert(record.sequence == 3);
                assert(record.type == "AfterRejectedRestore");
                assert(record.payload == Bytes("still-healthy"));
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 3);
    }

    return 0;
}
