#include <GPlatform/Events/EventOutbox.hpp>

#include <array>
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
        ("gplatform-outbox-ack-retry-race-" + std::to_string(nonce) + ".journal");
    const auto cleanup = [&] {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        auto lockPath = path;
        lockPath += ".lock";
        std::filesystem::remove(lockPath, ignored);
    };

    constexpr std::size_t rounds = 16;
    constexpr std::size_t updaterCount = 24;
    constexpr std::size_t acknowledgerCount = 8;

    for (std::size_t round = 0; round < rounds; ++round) {
        const EventId eventId{0xACCE0000ull + round};
        {
            EventOutbox outbox(path);
            OutboxEvent event;
            event.id = eventId;
            event.type = "outbox.ack-retry-race";
            event.destinationPeer = "ack-race-peer";
            event.destinationTopic = "ack-race-topic";
            assert(outbox.Append(event));

            std::latch ready(static_cast<std::ptrdiff_t>(
                updaterCount + acknowledgerCount));
            std::latch start(1);
            std::vector<std::thread> workers;
            workers.reserve(updaterCount + acknowledgerCount);

            for (std::size_t i = 0; i < updaterCount; ++i) {
                workers.emplace_back([&, i] {
                    ready.count_down();
                    start.wait();
                    switch (i % 3) {
                    case 0:
                        (void)outbox.RecordAttempt(eventId, 1000 + static_cast<std::int64_t>(i),
                                                   2000 + static_cast<std::int64_t>(i),
                                                   3000 + static_cast<std::int64_t>(i));
                        break;
                    case 1:
                        (void)outbox.ScheduleRetry(eventId, 4000 + static_cast<std::int64_t>(i),
                                                   "racing-retry-" + std::to_string(i));
                        break;
                    default:
                        (void)outbox.ResetRetry(eventId, 5000 + static_cast<std::int64_t>(i),
                                                "racing-reset-" + std::to_string(i));
                        break;
                    }
                });
            }

            for (std::size_t i = 0; i < acknowledgerCount; ++i) {
                workers.emplace_back([&] {
                    ready.count_down();
                    start.wait();
                    // Acknowledgement is idempotent: exactly one caller writes
                    // the terminal ACK; callers arriving later observe its tombstone.
                    assert(outbox.Acknowledge(eventId));
                });
            }

            ready.wait();
            start.count_down();
            for (auto& worker : workers) worker.join();

            assert(outbox.Pending().empty());
            assert(outbox.Size() == 0);
            assert(!outbox.Append(event));
        }

        // The terminal ACK must dominate every retry/reset record after replay,
        // regardless of which updater acquired the outbox lock first.
        {
            EventOutbox recovered(path);
            assert(recovered.Pending().empty());
            assert(recovered.Size() == 0);

            OutboxEvent duplicate;
            duplicate.id = eventId;
            duplicate.type = "outbox.ack-retry-race";
            duplicate.destinationPeer = "ack-race-peer";
            duplicate.destinationTopic = "ack-race-topic";
            assert(!recovered.Append(duplicate));
        }

        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        auto lockPath = path;
        lockPath += ".lock";
        std::filesystem::remove(lockPath, ignored);
    }

    cleanup();
    return 0;
}
