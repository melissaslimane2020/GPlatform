#include <GPlatform/Events/EventJournal.hpp>

#include <iostream>
#include <stdexcept>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

using namespace GPlatform::Events;

namespace {
void Check(bool condition, const char* expression, int line) {
    if (!condition) {
        throw std::runtime_error("EventJournalStorageMetricsRewriteRestoreTests failed at line " +
            std::to_string(line) + ": " + expression);
    }
}
}

#define CHECK(condition) Check(static_cast<bool>(condition), #condition, __LINE__)

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-rewrite-metrics-" + std::to_string(stamp));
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

void AssertPhysicalMetricsMatch(const EventJournal& journal) {
    const auto metrics = journal.StorageMetrics();
    std::error_code error;

    const auto actualBytes = std::filesystem::file_size(journal.Path(), error);
    CHECK(!error);
    assert(metrics.fileBytes == actualBytes);

    const auto actualModified = std::filesystem::last_write_time(journal.Path(), error);
    assert(!error);
    const auto expectedUnixMs = std::chrono::time_point_cast<std::chrono::milliseconds>(
        actualModified - std::filesystem::file_time_type::clock::now() +
        std::chrono::system_clock::now()).time_since_epoch().count();

    // The two clock conversions are sampled separately; tolerate scheduling
    // and clock-sampling drift without weakening the physical metadata check.
    const auto delta = metrics.fileModifiedAtUnixMs - expectedUnixMs;
    assert(delta >= -1000 && delta <= 1000);
    assert(metrics.fileModifiedAtUnixMs > 0);
}

void AssertReplay(const EventJournal& journal,
                  const std::vector<JournalRecord>& expected) {
    std::string error;
    std::size_t index = 0;
    assert(journal.Replay([&](const JournalRecord& actual) {
        assert(index < expected.size());
        assert(actual.sequence == index + 1);
        assert(actual.type == expected[index].type);
        assert(actual.payload == expected[index].payload);
        ++index;
        return true;
    }, error));
    assert(error.empty());
    assert(index == expected.size());
}
}

int main() {
    try {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "rewrite-restore.journal";
    const auto backupPath = temporary.path / "rewrite-restore.backup";

    EventJournal journal(journalPath);
    assert(journal.Append("OriginalOne", Bytes("original-payload-one")));
    assert(journal.Append("OriginalTwo", Bytes("original-payload-two")));
    const auto originalMetrics = journal.StorageMetrics();
    assert(originalMetrics.fileBytes > 0);
    AssertPhysicalMetricsMatch(journal);

    std::string error;
    assert(journal.BackupTo(backupPath, error));
    assert(error.empty());
    assert(std::filesystem::exists(backupPath));
    AssertPhysicalMetricsMatch(journal);

    const std::vector<JournalRecord> rewritten{
        JournalRecord{0, "Replacement", Bytes("replacement-payload")},
        JournalRecord{0, "ReplacementTwo", Bytes("second-replacement-payload")}
    };
    assert(journal.Rewrite(rewritten, error));
    assert(error.empty());
    assert(journal.LastSequence() == 2);
    AssertReplay(journal, rewritten);
    const auto rewrittenMetrics = journal.StorageMetrics();
    assert(rewrittenMetrics.fileBytes > 0);
    AssertPhysicalMetricsMatch(journal);

    // Restoring the saved snapshot must restore both the journal contents
    // and the storage metrics derived from the currently published file.
    assert(journal.RestoreFrom(backupPath, error));
    assert(error.empty());
    assert(journal.LastSequence() == 2);
    const std::vector<JournalRecord> original{
        JournalRecord{0, "OriginalOne", Bytes("original-payload-one")},
        JournalRecord{0, "OriginalTwo", Bytes("original-payload-two")}
    };
    AssertReplay(journal, original);
    const auto restoredMetrics = journal.StorageMetrics();
    assert(restoredMetrics.fileBytes == originalMetrics.fileBytes);
    AssertPhysicalMetricsMatch(journal);

    // An empty rewrite is a valid replacement and must report the actual
    // zero-byte file rather than stale pre-rewrite metrics.
    assert(journal.Rewrite({}, error));
    assert(error.empty());
    assert(journal.LastSequence() == 0);
    const auto emptyMetrics = journal.StorageMetrics();
    assert(emptyMetrics.fileBytes == 0);
    assert(emptyMetrics.fileModifiedAtUnixMs > 0);
    AssertPhysicalMetricsMatch(journal);

    // Reopening after replacement operations must reconstruct the same
    // physical metadata and sequence state from the published file.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 0);
        const auto reopenedMetrics = reopened.StorageMetrics();
        assert(reopenedMetrics.fileBytes == 0);
        assert(reopenedMetrics.fileModifiedAtUnixMs > 0);
        AssertPhysicalMetricsMatch(reopened);
        AssertReplay(reopened, {});
    }

    return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
