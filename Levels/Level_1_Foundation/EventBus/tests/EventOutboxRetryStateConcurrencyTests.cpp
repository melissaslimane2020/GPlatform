#include <GPlatform/Events/EventOutbox.hpp>

#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <latch>
#include <string>
#include <thread>
#include <vector>

using namespace GPlatform::Events;

int main()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::temp_directory_path() /
        ("gplatform-outbox-retry-concurrency-" + std::to_string(nonce) + ".journal");
    const auto cleanup = [&] {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        auto lockPath = path;
        lockPath += ".lock";
        std::filesystem::remove(lockPath, ignored);
    };

    constexpr std::size_t workerCount = 24;
    constexpr EventId eventId{0xA771};
    {
        EventOutbox outbox(path);
        OutboxEvent event;
        event.id = eventId;
        event.type = "outbox.retry.concurrent";
        event.destinationPeer = "retry-concurrency-peer";
        event.destinationTopic = "retry-concurrency-topic";
        assert(outbox.Append(event));

        // Simultaneous attempt records must each advance the durable retry
        // counter exactly once; no caller may overwrite another caller's count.
        std::latch ready(static_cast<std::ptrdiff_t>(workerCount));
        std::latch start(1);
        std::atomic_size_t successfulAttempts{0};
        std::vector<std::thread> workers;
        workers.reserve(workerCount);
        for (std::size_t i = 0; i < workerCount; ++i) {
            workers.emplace_back([&] {
                ready.count_down();
                start.wait();
                if (outbox.RecordAttempt(eventId, 100, 200, 250)) {
                    successfulAttempts.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }

        ready.wait();
        start.count_down();
        for (auto& worker : workers) worker.join();

        assert(successfulAttempts.load(std::memory_order_relaxed) == workerCount);
        auto pending = outbox.Pending();
        assert(pending.size() == 1);
        assert(pending.front().retryAttempts == workerCount);
        assert(pending.front().lastAttemptAtUnixMs == 100);
        assert(pending.front().ackDeadlineUnixMs == 200);
        assert(pending.front().nextAttemptAtUnixMs == 250);
        assert(pending.front().lastError.empty());

        // Concurrent retry scheduling is last-writer-wins as a complete
        // state transition: the timestamp and diagnostic must come from the
        // same call, never from two interleaved updates.
        std::latch scheduleReady(static_cast<std::ptrdiff_t>(workerCount));
        std::latch scheduleStart(1);
        std::atomic_size_t successfulSchedules{0};
        workers.clear();
        for (std::size_t i = 0; i < workerCount; ++i) {
            workers.emplace_back([&, i] {
                const auto nextAttempt = static_cast<std::int64_t>(1000 + i);
                const auto diagnostic = "transport-error-" + std::to_string(i);
                scheduleReady.count_down();
                scheduleStart.wait();
                if (outbox.ScheduleRetry(eventId, nextAttempt, diagnostic)) {
                    successfulSchedules.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }

        scheduleReady.wait();
        scheduleStart.count_down();
        for (auto& worker : workers) worker.join();

        assert(successfulSchedules.load(std::memory_order_relaxed) == workerCount);
        pending = outbox.Pending();
        assert(pending.size() == 1);
        assert(pending.front().retryAttempts == workerCount);
        assert(pending.front().lastAttemptAtUnixMs == 100);
        assert(pending.front().ackDeadlineUnixMs == 0);

        bool matchedCompleteSchedule = false;
        for (std::size_t i = 0; i < workerCount; ++i) {
            if (pending.front().nextAttemptAtUnixMs == static_cast<std::int64_t>(1000 + i) &&
                pending.front().lastError == "transport-error-" + std::to_string(i)) {
                matchedCompleteSchedule = true;
                break;
            }
        }
        assert(matchedCompleteSchedule);

        // Invalid concurrent updates must fail without changing the committed
        // retry state.
        std::latch invalidReady(static_cast<std::ptrdiff_t>(workerCount));
        std::latch invalidStart(1);
        std::atomic_size_t rejectedUpdates{0};
        workers.clear();
        for (std::size_t i = 0; i < workerCount; ++i) {
            workers.emplace_back([&] {
                invalidReady.count_down();
                invalidStart.wait();
                if (!outbox.RecordAttempt(eventId, 300, 299, 400)) {
                    rejectedUpdates.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }

        invalidReady.wait();
        invalidStart.count_down();
        for (auto& worker : workers) worker.join();

        assert(rejectedUpdates.load(std::memory_order_relaxed) == workerCount);
        const auto unchanged = outbox.Pending();
        assert(unchanged.size() == 1);
        assert(unchanged.front().retryAttempts == workerCount);
        assert(unchanged.front().nextAttemptAtUnixMs == pending.front().nextAttemptAtUnixMs);
        assert(unchanged.front().lastError == pending.front().lastError);
    }

    // The final serialized state must survive a fresh journal replay.
    {
        EventOutbox recovered(path);
        const auto pending = recovered.Pending();
        assert(pending.size() == 1);
        assert(pending.front().id == eventId);
        assert(pending.front().retryAttempts == workerCount);
        assert(pending.front().lastAttemptAtUnixMs == 100);
        assert(pending.front().ackDeadlineUnixMs == 0);
        bool matchedCompleteSchedule = false;
        for (std::size_t i = 0; i < workerCount; ++i) {
            if (pending.front().nextAttemptAtUnixMs == static_cast<std::int64_t>(1000 + i) &&
                pending.front().lastError == "transport-error-" + std::to_string(i)) {
                matchedCompleteSchedule = true;
                break;
            }
        }
        assert(matchedCompleteSchedule);
    }

    cleanup();
    return 0;
}
