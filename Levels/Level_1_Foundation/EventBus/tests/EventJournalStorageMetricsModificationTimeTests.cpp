#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <memory>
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
            ("gplatform-event-journal-mtime-" + std::to_string(stamp));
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

    const auto actualModified = std::filesystem::last_write_time(journal.Path(), error);
    assert(!error);
    const auto expectedUnixMs = std::chrono::time_point_cast<std::chrono::milliseconds>(
        actualModified - std::filesystem::file_time_type::clock::now() +
        std::chrono::system_clock::now()).time_since_epoch().count();
    // Filesystem clock conversion is sampled independently; allow a small
    // scheduling/clock-sampling tolerance while still validating the metric.
    const auto delta = metrics.fileModifiedAtUnixMs - expectedUnixMs;
    assert(delta >= -1000 && delta <= 1000);
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "mtime.journal";
    const auto failBeforeWrite = std::make_shared<bool>(false);

    EventJournal journal(journalPath, [failBeforeWrite](JournalFaultPoint point) {
        return point == JournalFaultPoint::BeforeWrite && *failBeforeWrite;
    });

    const auto emptyMetrics = journal.StorageMetrics();
    assert(emptyMetrics.fileBytes == 0);
    assert(emptyMetrics.fileModifiedAtUnixMs == 0);

    assert(journal.Append("Initial", Bytes("payload")));
    const auto committedMetrics = journal.StorageMetrics();
    assert(committedMetrics.fileBytes > 0);
    assert(committedMetrics.fileModifiedAtUnixMs > 0);
    AssertMetricsMatchFile(journal);

    // A pre-write rejection must not publish a new modification timestamp.
    *failBeforeWrite = true;
    assert(journal.AppendDetailed("Rejected", Bytes("not-written")) ==
        JournalAppendStatus::NotCommitted);
    const auto rejectedMetrics = journal.StorageMetrics();
    assert(rejectedMetrics.fileBytes == committedMetrics.fileBytes);
    assert(rejectedMetrics.fileModifiedAtUnixMs == committedMetrics.fileModifiedAtUnixMs);
    AssertMetricsMatchFile(journal);

    // A later successful append must refresh the reported physical metadata.
    *failBeforeWrite = false;
    assert(journal.Append("Second", Bytes("second-payload")));
    const auto secondMetrics = journal.StorageMetrics();
    assert(secondMetrics.fileBytes > committedMetrics.fileBytes);
    assert(secondMetrics.fileModifiedAtUnixMs > 0);
    AssertMetricsMatchFile(journal);

    // Reopen must reconstruct both storage metrics from the persisted file.
    {
        EventJournal reopened(journalPath);
        const auto reopenedMetrics = reopened.StorageMetrics();
        assert(reopenedMetrics.fileBytes == secondMetrics.fileBytes);
        assert(reopenedMetrics.fileModifiedAtUnixMs > 0);
        AssertMetricsMatchFile(reopened);
        assert(reopened.LastSequence() == 2);
    }

    return 0;
}
