#include <GPlatform/Events/EventOutbox.hpp>

#include <atomic>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <latch>
#include <thread>
#include <vector>

using namespace GPlatform::Events;

int main() {
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::temp_directory_path() /
        ("gplatform-outbox-concurrent-ack-" + std::to_string(nonce) + ".journal");
    const auto cleanup = [&] {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        auto lockPath = path;
        lockPath += ".lock";
        std::filesystem::remove(lockPath, ignored);
    };

    constexpr std::size_t workerCount = 24;
    const EventId eventId{0xA11CE};
    {
        EventOutbox outbox(path);
        OutboxEvent event;
        event.id = eventId;
        event.type = "distributed.ack.concurrent";
        event.sequence = 1;
        event.destinationPeer = "ack-race-peer";
        event.destinationTopic = "ack-race-topic";

        assert(outbox.Append(event));
        assert(!outbox.Acknowledge(EventId{0xBAD})); // Unknown identities fail closed.

        std::latch ready(static_cast<std::ptrdiff_t>(workerCount));
        std::latch start(1);
        std::atomic_size_t successfulAcks{0};
        std::vector<std::thread> workers;
        workers.reserve(workerCount);
        for (std::size_t i = 0; i < workerCount; ++i) {
            workers.emplace_back([&] {
                ready.count_down();
                start.wait();
                if (outbox.Acknowledge(eventId)) {
                    successfulAcks.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }

        ready.wait();
        start.count_down();
        for (auto& worker : workers) {
            worker.join();
        }

        // Acknowledgement is idempotent: exactly one durable transition is
        // needed, while every racing caller observes the acknowledged identity.
        assert(successfulAcks.load(std::memory_order_relaxed) == workerCount);
        assert(outbox.Size() == 0);
        assert(outbox.Pending().empty());
        assert(outbox.Acknowledge(eventId));

        // A tombstoned identity cannot be reintroduced as a new event.
        assert(!outbox.Append(event));
    }

    // The concurrent ACK and its tombstone must survive journal recovery.
    {
        EventOutbox recovered(path);
        assert(recovered.Size() == 0);
        assert(recovered.Pending().empty());
        assert(recovered.Acknowledge(eventId));
        OutboxEvent replay;
        replay.id = eventId;
        replay.type = "distributed.ack.concurrent";
        replay.sequence = 1;
        replay.destinationPeer = "ack-race-peer";
        replay.destinationTopic = "ack-race-topic";
        assert(!recovered.Append(replay));
        assert(!recovered.Acknowledge(EventId{0xBAD}));
    }

    cleanup();
    return 0;
}
