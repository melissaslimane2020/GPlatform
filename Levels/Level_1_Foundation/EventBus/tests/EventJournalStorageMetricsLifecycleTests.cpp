#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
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
            ("gplatform-event-journal-storage-metrics-" + std::to_string(stamp));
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

void AssertMetricsMatchFile(const EventJournal& journal) {
    const auto metrics = journal.StorageMetrics();
    std::error_code error;
    const auto actualBytes = std::filesystem::file_size(journal.Path(), error);
    assert(!error);
    assert(metrics.fileBytes == actualBytes);
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "metrics.journal";
    const auto backupPath = temporary.path / "metrics.backup";

    {
        EventJournal journal(journalPath);

        // A newly opened journal has no data file yet; metrics must report
        // zero bytes without requiring the caller to create the file.
        assert(journal.StorageMetrics().fileBytes == 0);

        assert(journal.Append("First", Bytes("one")));
        AssertMetricsMatchFile(journal);
        const auto firstSize = journal.StorageMetrics().fileBytes;
        assert(firstSize > 0);

        // Backup captures the current physical size. A later append must not
        // make the active journal's metrics stale or alter the backup.
        std::string error;
        assert(journal.BackupTo(backupPath, error));
        assert(error.empty());
        assert(std::filesystem::file_size(backupPath) == firstSize);

        assert(journal.Append("Second", Bytes("two-two")));
        AssertMetricsMatchFile(journal);
        assert(journal.StorageMetrics().fileBytes > firstSize);

        // Rewrite publishes a new compacted file. Metrics must describe the
        // replacement, including the valid zero-byte empty snapshot.
        assert(journal.Rewrite({}, error));
        assert(error.empty());
        assert(journal.LastSequence() == 0);
        assert(std::filesystem::file_size(journalPath) == 0);
        assert(journal.StorageMetrics().fileBytes == 0);

        assert(journal.Append("AfterEmptyRewrite", Bytes("fresh")));
        AssertMetricsMatchFile(journal);
        assert(journal.LastSequence() == 1);

        // Restore replaces the active file with the earlier backup. Metrics
        // and the sequence watermark must both follow the restored snapshot.
        assert(journal.RestoreFrom(backupPath, error));
        assert(error.empty());
        assert(journal.LastSequence() == 1);
        AssertMetricsMatchFile(journal);
        assert(journal.StorageMetrics().fileBytes == firstSize);
    }

    // Reacquiring the journal lock must preserve the same physical metrics
    // and logical sequence after backup restoration.
    {
        EventJournal reopened(journalPath);
        AssertMetricsMatchFile(reopened);
        assert(reopened.LastSequence() == 1);
        assert(reopened.StorageMetrics().fileBytes ==
            std::filesystem::file_size(journalPath));
    }

    return 0;
}
