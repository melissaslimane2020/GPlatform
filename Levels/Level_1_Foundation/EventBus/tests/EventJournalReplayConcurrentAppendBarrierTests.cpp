#include <GPlatform/Events/EventJournal.hpp>

#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <set>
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
            ("gplatform-event-journal-concurrent-append-barrier-" + std::to_string(stamp));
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
    constexpr std::size_t writerCount = 8;
    TemporaryDirectory temporary;
    EventJournal journal(temporary.path / "concurrent-append.journal");
    assert(journal.Append("Initial", Bytes("stable")));

    std::mutex gateMutex;
    std::condition_variable gate;
    bool visitorEntered = false;
    bool releaseVisitor = false;
    std::size_t writersReady = 0;
    std::atomic<std::size_t> completedWriters{0};
    std::atomic<std::size_t> successfulWriters{0};
    bool replaySucceeded = false;
    std::size_t replayedDuringBarrier = 0;
    std::string replayError;

    std::thread replayThread([&] {
        replaySucceeded = journal.Replay([&](const JournalRecord& record) {
            ++replayedDuringBarrier;
            assert(record.sequence == replayedDuringBarrier);
            assert(record.type == "Initial");
            std::unique_lock lock(gateMutex);
            visitorEntered = true;
            gate.notify_all();
            gate.wait(lock, [&] { return releaseVisitor; });
            return true;
        }, replayError);
    });

    {
        std::unique_lock lock(gateMutex);
        gate.wait(lock, [&] { return visitorEntered; });
    }

    std::vector<std::thread> writers;
    writers.reserve(writerCount);
    for (std::size_t index = 0; index < writerCount; ++index) {
        writers.emplace_back([&, index] {
            const auto type = "Concurrent-" + std::to_string(index);
            const auto payload = "payload-" + std::to_string(index);
            {
                std::lock_guard lock(gateMutex);
                ++writersReady;
            }
            gate.notify_all();

            if (journal.Append(type, Bytes(payload))) {
                successfulWriters.fetch_add(1, std::memory_order_relaxed);
            }
            completedWriters.fetch_add(1, std::memory_order_release);
            gate.notify_all();
        });
    }

    {
        std::unique_lock lock(gateMutex);
        gate.wait(lock, [&] { return writersReady == writerCount; });
        // Replay is deliberately paused inside its visitor while owning the
        // journal lock. Every writer has reached the append boundary, so none
        // may complete or become visible in this replay snapshot.
        assert(completedWriters.load(std::memory_order_acquire) == 0);
        assert(replayedDuringBarrier == 1);
        releaseVisitor = true;
    }
    gate.notify_all();

    replayThread.join();
    for (auto& writer : writers) {
        writer.join();
    }

    assert(replaySucceeded);
    assert(replayError.empty());
    assert(replayedDuringBarrier == 1);
    assert(successfulWriters.load(std::memory_order_relaxed) == writerCount);
    assert(completedWriters.load(std::memory_order_acquire) == writerCount);
    assert(journal.LastSequence() == writerCount + 1);

    // The next replay must observe every queued append exactly once, with
    // contiguous sequence numbers and no partially published records.
    std::set<std::string> observed;
    std::size_t replayedAfterBarrier = 0;
    std::string error;
    assert(journal.Replay([&](const JournalRecord& record) {
        ++replayedAfterBarrier;
        assert(record.sequence == replayedAfterBarrier);
        if (record.sequence == 1) {
            assert(record.type == "Initial");
            assert(record.payload == Bytes("stable"));
        } else {
            assert(observed.insert(record.type).second);
            const auto suffix = record.type.substr(std::string("Concurrent-").size());
            assert(record.type.starts_with("Concurrent-"));
            assert(record.payload == Bytes("payload-" + suffix));
        }
        return true;
    }, error));
    assert(error.empty());
    assert(replayedAfterBarrier == writerCount + 1);
    assert(observed.size() == writerCount);
    return 0;
}
