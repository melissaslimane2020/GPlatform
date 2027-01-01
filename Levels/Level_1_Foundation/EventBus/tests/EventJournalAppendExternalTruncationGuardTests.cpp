#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-external-truncation-guard-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "externally-truncated.journal";

    {
        EventJournal journal(journalPath);
        std::uint64_t firstSequence = 0;
        assert(journal.Append("Committed", {}, &firstSequence));
        assert(firstSequence == 1);

        // Simulate an external actor damaging a non-empty backing file while
        // this EventJournal instance remains alive.
        std::filesystem::resize_file(journalPath, 5);
        const auto damagedSize = std::filesystem::file_size(journalPath);

        std::uint64_t unpublishedSequence = 77;
        assert(journal.AppendDetailed("MustNotAppend", {}, &unpublishedSequence) ==
            JournalAppendStatus::DurabilityUncertain);
        assert(unpublishedSequence == 77);
        assert(journal.LastSequence() == 1);
        assert(journal.LastAppendStatus() == JournalAppendStatus::DurabilityUncertain);
        assert(std::filesystem::file_size(journalPath) == damagedSize);
    }

    // A fresh owner must still be able to recover the incomplete tail without
    // the rejected append having made the damaged journal worse.
    {
        EventJournal recovered(journalPath);
        const auto report = recovered.LastRecoveryReport();
        assert(report.repaired);
        assert(report.originalBytes == 5);
        assert(report.recoveredBytes == 0);
        assert(report.lastValidSequence == 0);
        assert(recovered.LastSequence() == 0);
        assert(!report.backupPath.empty());
        assert(std::filesystem::exists(report.backupPath));
        assert(std::filesystem::file_size(report.backupPath) == 5);
    }

    return 0;
}
