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
            ("gplatform-event-journal-metrics-uncertain-" + std::to_string(stamp));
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
    const auto journalPath = temporary.path / "uncertain-append.journal";

    std::uint64_t uncertainSequence = 77;
    std::uint64_t uncertainFileBytes = 0;
    {
        EventJournal journal(journalPath, [](JournalFaultPoint point) {
            return point == JournalFaultPoint::AfterWriteBeforeFlush;
        });

        const auto status = journal.AppendDetailed(
            "WrittenButUncertain", Bytes("visible-but-not-confirmed-durable"),
            &uncertainSequence);
        assert(status == JournalAppendStatus::DurabilityUncertain);
        assert(journal.LastAppendStatus() == JournalAppendStatus::DurabilityUncertain);
        assert(uncertainSequence == 77);
        assert(journal.LastSequence() == 1);

        // An uncertain durability result must still report the physical file
        // size actually visible on disk, not the last confirmed size.
        AssertMetricsMatchFile(journal);
        uncertainFileBytes = journal.StorageMetrics().fileBytes;
        assert(uncertainFileBytes > 0);

        // The unhealthy instance cannot append again, and the rejected call
        // must not change its physical storage metrics.
        assert(journal.AppendDetailed("Blocked", Bytes("must-not-append")) ==
            JournalAppendStatus::DurabilityUncertain);
        assert(journal.StorageMetrics().fileBytes == uncertainFileBytes);
        AssertMetricsMatchFile(journal);
    }

    // Reopening validates the uncertain record and initializes metrics from
    // the recovered on-disk state before accepting another append.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 1);
        assert(!reopened.LastRecoveryReport().repaired);
        assert(reopened.StorageMetrics().fileBytes == uncertainFileBytes);
        AssertMetricsMatchFile(reopened);

        std::string error;
        std::size_t replayed = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++replayed;
            assert(record.sequence == 1);
            assert(record.type == "WrittenButUncertain");
            assert(record.payload == Bytes("visible-but-not-confirmed-durable"));
            return true;
        }, error));
        assert(error.empty());
        assert(replayed == 1);

        std::uint64_t committedSequence = 0;
        assert(reopened.Append("AfterUncertainRestart", Bytes("committed"),
            &committedSequence));
        assert(committedSequence == 2);
        assert(reopened.LastSequence() == 2);
        assert(reopened.StorageMetrics().fileBytes > uncertainFileBytes);
        AssertMetricsMatchFile(reopened);
    }

    // A second open verifies that the metrics still match the complete
    // two-record journal after the recovery append has been closed.
    {
        EventJournal reopenedAgain(journalPath);
        assert(reopenedAgain.LastSequence() == 2);
        AssertMetricsMatchFile(reopenedAgain);
    }

    return 0;
}
