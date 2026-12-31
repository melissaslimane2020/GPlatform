#include <GPlatform/Events/EventJournal.hpp>

#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-replay-maintenance-" + std::to_string(stamp));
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

void AssertMaintenanceWaitsForReplay(
    EventJournal& journal,
    const std::function<bool(std::string&)>& maintenance,
    std::size_t expectedReplayRecords) {
    std::mutex gateMutex;
    std::condition_variable gate;
    bool visitorEntered = false;
    bool releaseVisitor = false;
    std::atomic<bool> maintenanceAttempted{false};
    std::atomic<bool> maintenanceCompleted{false};
    bool replaySucceeded = false;
    bool maintenanceSucceeded = false;
    std::size_t replayed = 0;
    std::string replayError;
    std::string maintenanceError;

    std::thread replayThread([&] {
        replaySucceeded = journal.Replay([&](const JournalRecord& record) {
            ++replayed;
            assert(record.sequence == replayed);
            if (replayed == 1) {
                std::unique_lock lock(gateMutex);
                visitorEntered = true;
                gate.notify_all();
                gate.wait(lock, [&] { return releaseVisitor; });
            }
            return true;
        }, replayError);
    });

    {
        std::unique_lock lock(gateMutex);
        gate.wait(lock, [&] { return visitorEntered; });
    }

    std::thread maintenanceThread([&] {
        maintenanceAttempted.store(true, std::memory_order_release);
        maintenanceSucceeded = maintenance(maintenanceError);
        maintenanceCompleted.store(true, std::memory_order_release);
        gate.notify_all();
    });

    while (!maintenanceAttempted.load(std::memory_order_acquire)) {
        std::this_thread::yield();
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    const bool wasBlocked = !maintenanceCompleted.load(std::memory_order_acquire);

    {
        std::lock_guard lock(gateMutex);
        releaseVisitor = true;
    }
    gate.notify_all();

    replayThread.join();
    maintenanceThread.join();

    assert(wasBlocked);
    assert(replaySucceeded);
    assert(replayError.empty());
    assert(replayed == expectedReplayRecords);
    assert(maintenanceSucceeded);
    assert(maintenanceError.empty());
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "active.journal";
    const auto backupPath = temporary.path / "snapshot.backup";
    const auto restoreSourcePath = temporary.path / "restore-source.journal";
    const auto restoreBackupPath = temporary.path / "restore.backup";

    EventJournal journal(journalPath);
    assert(journal.Append("InitialA", Bytes("alpha")));
    assert(journal.Append("InitialB", Bytes("beta")));

    // Backup must wait until replay releases its stable read view.
    AssertMaintenanceWaitsForReplay(journal, [&](std::string& error) {
        return journal.BackupTo(backupPath, error);
    }, 2);
    {
        EventJournal backup(backupPath);
        assert(backup.LastSequence() == 2);
        std::string error;
        std::size_t count = 0;
        assert(backup.Replay([&](const JournalRecord&) {
            ++count;
            return true;
        }, error));
        assert(error.empty());
        assert(count == 2);
    }

    // Rewrite must not replace the file while a visitor is consuming it.
    const std::vector<JournalRecord> compacted{
        JournalRecord{0, "Compacted", Bytes("snapshot")}
    };
    AssertMaintenanceWaitsForReplay(journal, [&](std::string& error) {
        return journal.Rewrite(compacted, error);
    }, 2);
    assert(journal.LastSequence() == 1);

    // Prepare a distinct, valid two-record restore image.
    {
        EventJournal source(restoreSourcePath);
        assert(source.Append("RestoredA", Bytes("one")));
        assert(source.Append("RestoredB", Bytes("two")));
        std::string error;
        assert(source.BackupTo(restoreBackupPath, error));
        assert(error.empty());
    }

    // Restore must also wait; replay sees the pre-restore compacted record,
    // while the next operation observes the complete restored snapshot.
    AssertMaintenanceWaitsForReplay(journal, [&](std::string& error) {
        return journal.RestoreFrom(restoreBackupPath, error);
    }, 1);
    assert(journal.LastSequence() == 2);

    std::string error;
    std::size_t restored = 0;
    assert(journal.Replay([&](const JournalRecord& record) {
        ++restored;
        assert(record.sequence == restored);
        if (restored == 1) {
            assert(record.type == "RestoredA");
            assert(record.payload == Bytes("one"));
        } else {
            assert(record.type == "RestoredB");
            assert(record.payload == Bytes("two"));
        }
        return true;
    }, error));
    assert(error.empty());
    assert(restored == 2);
    return 0;
}
