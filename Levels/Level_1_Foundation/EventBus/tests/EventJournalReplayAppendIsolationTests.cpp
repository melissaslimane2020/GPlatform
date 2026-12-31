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
            ("gplatform-event-journal-replay-append-isolation-" + std::to_string(stamp));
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
    const auto journalPath = temporary.path / "replay-append-isolation.journal";
    EventJournal journal(journalPath);
    assert(journal.Append("First", Bytes("one")));
    assert(journal.Append("Second", Bytes("two")));

    std::mutex gateMutex;
    std::condition_variable gate;
    bool visitorEntered = false;
    bool releaseVisitor = false;
    std::atomic<bool> appendAttempted{false};
    std::atomic<bool> appendCompleted{false};
    bool appendSucceeded = false;
    bool replaySucceeded = false;
    std::size_t replayed = 0;
    std::string error;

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
        }, error);
    });

    {
        std::unique_lock lock(gateMutex);
        gate.wait(lock, [&] { return visitorEntered; });
    }

    std::thread appendThread([&] {
        {
            std::lock_guard lock(gateMutex);
            appendAttempted.store(true, std::memory_order_release);
        }
        gate.notify_all();
        appendSucceeded = journal.Append("Third", Bytes("three"));
        appendCompleted.store(true, std::memory_order_release);
        gate.notify_all();
    });

    {
        std::unique_lock lock(gateMutex);
        gate.wait(lock, [&] { return appendAttempted.load(std::memory_order_acquire); });
    }

    // Give the competing append an opportunity to complete. It must remain
    // blocked until Replay finishes, preserving one consistent replay view.
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const bool appendWasIsolated = !appendCompleted.load(std::memory_order_acquire);

    {
        std::lock_guard lock(gateMutex);
        releaseVisitor = true;
    }
    gate.notify_all();

    replayThread.join();
    appendThread.join();

    assert(appendWasIsolated);
    assert(replaySucceeded);
    assert(error.empty());
    assert(replayed == 2);
    assert(appendSucceeded);
    assert(appendCompleted.load(std::memory_order_acquire));
    assert(journal.LastSequence() == 3);

    // Once the replay snapshot releases its lock, the appended record must be
    // visible in the next replay and retain the next monotonic sequence.
    replayed = 0;
    assert(journal.Replay([&](const JournalRecord& record) {
        ++replayed;
        assert(record.sequence == replayed);
        if (record.sequence == 3) {
            assert(record.type == "Third");
            assert(record.payload == Bytes("three"));
        }
        return true;
    }, error));
    assert(error.empty());
    assert(replayed == 3);
    return 0;
}
