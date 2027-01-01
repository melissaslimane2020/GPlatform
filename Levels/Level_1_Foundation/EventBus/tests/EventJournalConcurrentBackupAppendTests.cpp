#include <GPlatform/Events/EventJournal.hpp>

#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

using namespace GPlatform::Events;

namespace {
constexpr std::size_t WriterCount = 6;
constexpr std::size_t RecordsPerWriter = 25;
constexpr std::size_t SnapshotCount = 16;

struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-concurrent-backup-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

std::vector<std::byte> Bytes(const std::string& value) {
    std::vector<std::byte> result;
    result.reserve(value.size());
    for (const unsigned char ch : value) {
        result.push_back(static_cast<std::byte>(ch));
    }
    return result;
}

struct RecordValue {
    std::string type;
    std::vector<std::byte> payload;

    bool operator==(const RecordValue&) const = default;
};

std::vector<RecordValue> ReadRecords(EventJournal& journal) {
    std::vector<RecordValue> records;
    std::string error;
    assert(journal.Replay([&](const JournalRecord& record) {
        assert(record.sequence == records.size() + 1);
        records.push_back({record.type, record.payload});
        return true;
    }, error));
    assert(error.empty());
    return records;
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "concurrent-backup.journal";
    std::array<std::filesystem::path, SnapshotCount> backupPaths;
    for (std::size_t index = 0; index < SnapshotCount; ++index) {
        backupPaths[index] = temporary.path / ("snapshot-" + std::to_string(index) + ".journal");
    }

    std::atomic<bool> start{false};
    std::atomic<bool> appendFailure{false};
    std::atomic<bool> backupFailure{false};
    std::array<std::vector<RecordValue>, WriterCount> expectedByWriter;

    {
        EventJournal journal(journalPath);
        assert(journal.Append("Baseline", Bytes("stable")));

        std::vector<std::thread> writers;
        writers.reserve(WriterCount);
        for (std::size_t writer = 0; writer < WriterCount; ++writer) {
            writers.emplace_back([&, writer] {
                while (!start.load(std::memory_order_acquire)) {
                    std::this_thread::yield();
                }

                auto& expected = expectedByWriter[writer];
                expected.reserve(RecordsPerWriter);
                for (std::size_t ordinal = 0; ordinal < RecordsPerWriter; ++ordinal) {
                    const auto type = "Writer-" + std::to_string(writer);
                    const auto payload = Bytes(std::to_string(writer) + ":" + std::to_string(ordinal));
                    if (!journal.Append(type, payload)) {
                        appendFailure.store(true, std::memory_order_release);
                        return;
                    }
                    expected.push_back({type, payload});
                }
            });
        }

        std::thread snapshotter([&] {
            while (!start.load(std::memory_order_acquire)) {
                std::this_thread::yield();
            }

            for (std::size_t index = 0; index < SnapshotCount; ++index) {
                std::string error;
                if (!journal.BackupTo(backupPaths[index], error) || !error.empty()) {
                    backupFailure.store(true, std::memory_order_release);
                    return;
                }
                // Interleave snapshots with writers instead of taking all
                // snapshots before or after the append workload.
                std::this_thread::yield();
            }
        });

        start.store(true, std::memory_order_release);
        for (auto& writer : writers) {
            writer.join();
        }
        snapshotter.join();

        assert(!appendFailure.load(std::memory_order_acquire));
        assert(!backupFailure.load(std::memory_order_acquire));
        assert(journal.LastSequence() == 1 + WriterCount * RecordsPerWriter);
    }

    // Every backup is a point-in-time prefix of the final journal. This
    // checks that BackupTo and concurrent Append share one consistent
    // serialization boundary: no torn record, duplicate sequence, or
    // snapshot assembled from different journal states is permitted.
    std::vector<RecordValue> finalRecords;
    {
        EventJournal finalJournal(journalPath);
        finalRecords = ReadRecords(finalJournal);
    }
    assert(finalRecords.size() == 1 + WriterCount * RecordsPerWriter);
    assert((finalRecords.front() == RecordValue{"Baseline", Bytes("stable")}));

    for (const auto& backupPath : backupPaths) {
        EventJournal backup(backupPath);
        const auto snapshot = ReadRecords(backup);
        assert(!snapshot.empty());
        assert(snapshot.size() <= finalRecords.size());
        for (std::size_t index = 0; index < snapshot.size(); ++index) {
            assert(snapshot[index] == finalRecords[index]);
        }
    }

    // Verify that all writer records survived in the final journal exactly
    // once, and each writer's own submission order was preserved.
    std::array<std::size_t, WriterCount> nextOrdinal{};
    for (std::size_t index = 1; index < finalRecords.size(); ++index) {
        const auto& record = finalRecords[index];
        assert(record.type.starts_with("Writer-"));
        const auto writerText = record.type.substr(std::string("Writer-").size());
        const auto writer = static_cast<std::size_t>(std::stoull(writerText));
        assert(writer < WriterCount);
        assert(nextOrdinal[writer] < RecordsPerWriter);
        assert(record == expectedByWriter[writer][nextOrdinal[writer]]);
        ++nextOrdinal[writer];
    }
    for (const auto count : nextOrdinal) {
        assert(count == RecordsPerWriter);
    }

    return 0;
}
