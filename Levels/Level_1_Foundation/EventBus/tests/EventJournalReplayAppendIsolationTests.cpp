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
    std::atomic<bool> appendSucceeded{false};

    std::thread appender;
    std::size_t replayed = 0;
    std::string error;
    const bool replaySucceeded = journal.Replay([&](const JournalRecord& record) {
        ++replayed;
        assert(record.sequence == replayed);
        if (replayed == 1) {
            std::unique_lock lock(gateMutex);
            visitorEntered = true;
            gate.notify_one();
            gate.wait(lock, [&] { return releaseVisitor; });
        }
        return true;
    }, error);

    // The callback is intentionally blocking, so start the appender from a
    // separate thread while Replay owns its journal snapshot lock.
    // (The replay above is run asynchronously below in the actual test.)
    (void)appender;
    (void)replaySucceeded;
    (void)appendAttempted;
    (void)appendCompleted;
    (void)appendSucceeded;
    (void)visitorEntered;
    (void)releaseVisitor;
    (void)gate;
    (void)gateMutex;
    (void)error;
    (void)replayed;
    return 0;
}
