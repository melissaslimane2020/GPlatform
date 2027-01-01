#include <GPlatform/Events/EventJournal.hpp>

#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <filesystem>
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
            ("gplatform-event-journal-concurrent-replay-" + std::to_string(stamp));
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
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "concurrent-replay.journal";
    EventJournal journal(journalPath);
    assert(journal.Append("First", Bytes("one")));
    assert(journal.Append("Second", Bytes("two")));

    std::mutex gateMutex;
    std::condition_variable gate;
    bool firstVisitorEntered = false;
    bool releaseFirstVisitor = false;
    std::atomic<bool> secondReplayAttempted{false};
    std::atomic<bool> secondReplayCompleted{false};
    std::atomic<int> activeVisitors{0};
    std::atomic<int> maximumConcurrentVisitors{0};
    bool firstReplaySucceeded = false;
    bool secondReplaySucceeded = false;
    std::size_t firstVisited = 0;
    std::size_t secondVisited = 0;
    std::string firstError;
    std::string secondError;

    auto trackVisitor = [&](std::size_t& visited, const JournalRecord& record) {
        const int active = activeVisitors.fetch_add(1, std::memory_order_acq_rel) + 1;
        int observed = maximumConcurrentVisitors.load(std::memory_order_relaxed);
        while (observed < active &&
               !maximumConcurrentVisitors.compare_exchange_weak(
                   observed, active, std::memory_order_relaxed)) {
        }

        ++visited;
        assert(record.sequence == visited);
        if (visited == 1) {
            assert(record.type == "First");
            assert(record.payload == Bytes("one"));
        } else {
            assert(record.sequence == 2);
            assert(record.type == "Second");
            assert(record.payload == Bytes("two"));
        }
        activeVisitors.fetch_sub(1, std::memory_order_acq_rel);
        return true;
    };

    std::thread firstReplay([&] {
        firstReplaySucceeded = journal.Replay([&](const JournalRecord& record) {
            if (firstVisited == 0) {
                std::unique_lock lock(gateMutex);
                firstVisitorEntered = true;
                gate.notify_all();
                gate.wait(lock, [&] { return releaseFirstVisitor; });
            }
            return trackVisitor(firstVisited, record);
        }, firstError);
    });

    {
        std::unique_lock lock(gateMutex);
        gate.wait(lock, [&] { return firstVisitorEntered; });
    }

    std::thread secondReplay([&] {
        secondReplayAttempted.store(true, std::memory_order_release);
        gate.notify_all();
        secondReplaySucceeded = journal.Replay([&](const JournalRecord& record) {
            return trackVisitor(secondVisited, record);
        }, secondError);
        secondReplayCompleted.store(true, std::memory_order_release);
        gate.notify_all();
    });

    while (!secondReplayAttempted.load(std::memory_order_acquire)) {
        std::this_thread::yield();
    }

    // The first Replay owns the journal mutex while its visitor is blocked.
    // A second Replay must not enter application code until the first exits.
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const bool secondReplayWasSerialized =
        !secondReplayCompleted.load(std::memory_order_acquire);
    const int concurrentVisitorsBeforeRelease =
        maximumConcurrentVisitors.load(std::memory_order_relaxed);

    {
        std::lock_guard lock(gateMutex);
        releaseFirstVisitor = true;
    }
    gate.notify_all();

    firstReplay.join();
    secondReplay.join();

    assert(secondReplayWasSerialized);
    assert(concurrentVisitorsBeforeRelease == 0);
    assert(firstReplaySucceeded);
    assert(secondReplaySucceeded);
    assert(firstError.empty());
    assert(secondError.empty());
    assert(firstVisited == 2);
    assert(secondVisited == 2);
    assert(maximumConcurrentVisitors.load(std::memory_order_relaxed) == 1);
    assert(activeVisitors.load(std::memory_order_relaxed) == 0);
    assert(journal.LastSequence() == 2);

    // Both serialized reads are observational only; reopening still sees the
    // same complete durable sequence.
    EventJournal reopened(journalPath);
    assert(reopened.LastSequence() == 2);
    std::size_t reopenedVisited = 0;
    std::string reopenError;
    assert(reopened.Replay([&](const JournalRecord& record) {
        ++reopenedVisited;
        assert(record.sequence == reopenedVisited);
        return true;
    }, reopenError));
    assert(reopenError.empty());
    assert(reopenedVisited == 2);
    return 0;
}
