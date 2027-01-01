#include <GPlatform/Events/EventJournal.hpp>

#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-rewrite-append-barrier-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

std::vector<std::byte> Bytes(const char* value) {
    std::vector<std::byte> result;
    for (const unsigned char ch : std::string(value)) {
        result.push_back(static_cast<std::byte>(ch));
    }
    return result;
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "rewrite-append-barrier.journal";

    std::mutex gateMutex;
    std::condition_variable gateChanged;
    bool appendReachedFaultPoint = false;
    bool releaseAppend = false;
    std::atomic<bool> rewriteCallStarted{false};

    JournalAppendStatus appendStatus = JournalAppendStatus::NotCommitted;
    std::uint64_t appendSequence = 0xfeedu;
    bool rewriteSucceeded = false;
    std::string rewriteError;

    {
        EventJournal journal(journalPath, [&](JournalFaultPoint point) {
            if (point != JournalFaultPoint::BeforeWrite) {
                return false;
            }

            std::unique_lock lock(gateMutex);
            appendReachedFaultPoint = true;
            gateChanged.notify_all();
            gateChanged.wait(lock, [&] { return releaseAppend; });
            return false;
        });

        std::thread appender([&] {
            appendStatus = journal.AppendDetailed(
                "ConcurrentAppend", Bytes("append-before-rewrite"), &appendSequence);
        });

        {
            std::unique_lock lock(gateMutex);
            gateChanged.wait(lock, [&] { return appendReachedFaultPoint; });
        }

        // Rewrite must serialize behind the append that currently owns the
        // journal mutex. Once the append is released and committed, Rewrite
        // replaces that complete state with its supplied snapshot.
        std::thread rewriter([&] {
            rewriteCallStarted.store(true, std::memory_order_release);
            const std::vector<JournalRecord> replacement{
                JournalRecord{77, "RewrittenSnapshot", Bytes("replacement")}
            };
            rewriteSucceeded = journal.Rewrite(replacement, rewriteError);
        });

        while (!rewriteCallStarted.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }

        {
            std::lock_guard lock(gateMutex);
            releaseAppend = true;
        }
        gateChanged.notify_all();

        appender.join();
        rewriter.join();

        assert(appendStatus == JournalAppendStatus::Committed);
        assert(appendSequence == 1);
        assert(rewriteSucceeded);
        assert(rewriteError.empty());
        assert(journal.LastSequence() == 1);
    }

    // The persisted file must contain the complete replacement snapshot,
    // not a partial append, a mixed state, or stale in-memory sequence data.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 1);

        std::size_t replayed = 0;
        std::string error;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++replayed;
            assert(record.sequence == 1);
            assert(record.type == "RewrittenSnapshot");
            assert(record.payload == Bytes("replacement"));
            return true;
        }, error));
        assert(error.empty());
        assert(replayed == 1);

        std::uint64_t nextSequence = 0;
        assert(reopened.Append("AfterRewrite", Bytes("next"), &nextSequence));
        assert(nextSequence == 2);
        assert(reopened.LastSequence() == 2);
    }

    return 0;
}
