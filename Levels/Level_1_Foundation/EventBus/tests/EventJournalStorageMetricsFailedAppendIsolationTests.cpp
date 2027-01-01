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
            ("gplatform-event-journal-metrics-failed-append-" + std::to_string(stamp));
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
    const auto journalPath = temporary.path / "append-isolation.journal";
    const auto shouldFailBeforeWrite = std::make_shared<bool>(false);

    EventJournal journal(journalPath, [shouldFailBeforeWrite](JournalFaultPoint point) {
        return point == JournalFaultPoint::BeforeWrite && *shouldFailBeforeWrite;
    });

    assert(journal.StorageMetrics().fileBytes == 0);
    assert(journal.LastSequence() == 0);

    // Establish a committed baseline before injecting a deterministic failure.
    assert(journal.Append("Baseline", Bytes("stable")));
    AssertMetricsMatchFile(journal);
    const auto baselineBytes = journal.StorageMetrics().fileBytes;
    assert(baselineBytes > 0);
    assert(journal.LastSequence() == 1);

    *shouldFailBeforeWrite = true;
    std::uint64_t rejectedSequence = 99;
    const auto rejected = journal.AppendDetailed(
        "RejectedByFaultInjector", Bytes("must-not-be-persisted"), &rejectedSequence);

    assert(rejected == JournalAppendStatus::NotCommitted);
    assert(journal.LastAppendStatus() == JournalAppendStatus::NotCommitted);
    assert(journal.LastSequence() == 1);
    assert(rejectedSequence == 99);
    assert(journal.StorageMetrics().fileBytes == baselineBytes);
    AssertMetricsMatchFile(journal);

    // Validation failures must have the same no-publication guarantee and
    // must not change either the sequence watermark or physical file metrics.
    const auto invalidType = journal.AppendDetailed("", Bytes("invalid"));
    assert(invalidType == JournalAppendStatus::NotCommitted);
    assert(journal.LastSequence() == 1);
    assert(journal.StorageMetrics().fileBytes == baselineBytes);
    AssertMetricsMatchFile(journal);

    // Once the injected failure is removed, the next append must reuse the
    // next contiguous sequence and metrics must reflect only committed bytes.
    *shouldFailBeforeWrite = false;
    std::uint64_t committedSequence = 0;
    assert(journal.Append("AfterRejectedAppend", Bytes("committed"), &committedSequence));
    assert(committedSequence == 2);
    assert(journal.LastSequence() == 2);
    assert(journal.StorageMetrics().fileBytes > baselineBytes);
    AssertMetricsMatchFile(journal);

    std::string error;
    std::size_t replayed = 0;
    assert(journal.Replay([&](const JournalRecord& record) {
        ++replayed;
        assert(record.sequence == replayed);
        return true;
    }, error));
    assert(error.empty());
    assert(replayed == 2);

    return 0;
}
