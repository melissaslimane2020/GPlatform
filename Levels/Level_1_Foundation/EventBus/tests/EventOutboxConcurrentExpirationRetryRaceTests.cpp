#include <GPlatform/Events/EventOutbox.hpp>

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
    constexpr std::size_t rounds = 8;
    constexpr std::size_t expirerCount = 8;
    constexpr std::size_t retryUpdaterCount = 16;

    for (std::size_t round = 0; round < rounds; ++round) {
        const auto path = std::filesystem::temp_directory_path() /
            ("gplatform-outbox-expiration-retry-race-" +
             std::to_string(nonce) + "-" + std::to_string(round) + ".journal");
        const auto cleanup = [&] {
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
            auto lockPath = path;
            lockPath += ".lock";
            std::filesystem::remove(lockPath, ignored);
        };

        const EventId eventId{0xE7700000ull + round};
        constexpr std::int64_t expirationTime = 500;
        {
            EventOutbox outbox(path);
            OutboxEvent event;
            event.id = eventId;
            event.type = "outbox.expiration-retry-race";
            event.destinationPeer = "expiration-race-peer";
            event.destinationTopic = "expiration-race-topic";
            event.expiresAtUnixMs = expirationTime;
            assert(outbox.Append(event));
            assert(outbox.RecordAttempt(eventId, 100, 200, 250));
            assert(outbox.Expire(-1) == 0);

            // Expiration is a terminal durable transition. Retry-state updates
            // may win before it, but must never resurrect an event after it.
            std::latch ready(static_cast<std::ptrdiff_t>(
                expirerCount + retryUpdaterCount));
            std::latch start(1);
            std::atomic_size_t expiredEvents{0};
            std::vector<std::thread> workers;
            workers.reserve(expirerCount + retryUpdaterCount);

            for (std::size_t i = 0; i < expirerCount; ++i) {
                workers.emplace_back([&] {
                    ready.count_down();
                    start.wait();
                    expiredEvents.fetch_add(outbox.Expire(expirationTime),
                                            std::memory_order_relaxed);
                });
            }

            for (std::size_t i = 0; i < retryUpdaterCount; ++i) {
                workers.emplace_back([&, i] {
                    ready.count_down();
                    start.wait();
                    const auto timestamp = static_cast<std::int64_t>(600 + i);
                    switch (i % 3) {
                    case 0:
                        (void)outbox.RecordAttempt(eventId, timestamp,
                                                   timestamp + 10, timestamp + 20);
                        break;
                    case 1:
                        (void)outbox.ScheduleRetry(
                            eventId, timestamp + 30,
                            "racing-expiration-retry-" + std::to_string(i));
                        break;
                    default:
                        (void)outbox.ResetRetry(
                            eventId, timestamp + 40,
                            "racing-expiration-reset-" + std::to_string(i));
                        break;
                    }
                });
            }

            ready.wait();
            start.count_down();
            for (auto& worker : workers) {
                worker.join();
            }

            // Exactly one expirer observes and durably removes the event.
            assert(expiredEvents.load(std::memory_order_relaxed) == 1);
            assert(outbox.Size() == 0);
            assert(outbox.Pending().empty());
            assert(outbox.Expire(expirationTime) == 0);
            assert(!outbox.Append(event));
        }

        // The expiration tombstone must dominate every retry record after
        // recovery, regardless of which operation acquired the lock first.
        {
            EventOutbox recovered(path);
            assert(recovered.Size() == 0);
            assert(recovered.Pending().empty());
            assert(recovered.Expire(expirationTime) == 0);

            OutboxEvent duplicate;
            duplicate.id = eventId;
            duplicate.type = "outbox.expiration-retry-race";
            duplicate.destinationPeer = "expiration-race-peer";
            duplicate.destinationTopic = "expiration-race-topic";
            duplicate.expiresAtUnixMs = expirationTime;
            assert(!recovered.Append(duplicate));
        }

        cleanup();
    }

    return 0;
}
