#include <GPlatform/Events/EventOutbox.hpp>

#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <latch>
#include <thread>
#include <vector>

using namespace GPlatform::Events;

int main()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::temp_directory_path() /
        ("gplatform-outbox-concurrent-append-" + std::to_string(nonce) + ".journal");
    const auto cleanup = [&] {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        auto lockPath = path;
        lockPath += ".lock";
        std::filesystem::remove(lockPath, ignored);
    };

    constexpr std::size_t contendersPerVersion = 16;
    constexpr std::size_t contenderCount = contendersPerVersion * 2;
    constexpr EventId eventId{0x1D3A710};

    OutboxEvent first;
    first.id = eventId;
    first.type = "outbox.concurrent-idempotency";
    first.destinationPeer = "append-race-peer";
    first.destinationTopic = "append-race-topic";
    first.payload = {std::byte{0x11}, std::byte{0x22}};

    OutboxEvent conflicting = first;
    conflicting.payload = {std::byte{0x33}, std::byte{0x44}};

    {
        EventOutbox outbox(path);
        std::latch ready(static_cast<std::ptrdiff_t>(contenderCount));
        std::latch start(1);
        std::array<std::atomic_size_t, 2> accepted{};
        std::atomic_size_t insertedCount{0};
        std::vector<std::thread> workers;
        workers.reserve(contenderCount);

        for (std::size_t i = 0; i < contenderCount; ++i) {
            workers.emplace_back([&, i] {
                const std::size_t version = i < contendersPerVersion ? 0 : 1;
                OutboxEvent candidate = version == 0 ? first : conflicting;
                bool inserted = false;
                ready.count_down();
                start.wait();
                if (outbox.Append(std::move(candidate), &inserted)) {
                    accepted[version].fetch_add(1, std::memory_order_relaxed);
                }
                if (inserted) {
                    insertedCount.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }

        ready.wait();
        start.count_down();
        for (auto& worker : workers) {
            worker.join();
        }

        const auto firstAccepted = accepted[0].load(std::memory_order_relaxed);
        const auto conflictingAccepted = accepted[1].load(std::memory_order_relaxed);
        assert((firstAccepted == contendersPerVersion && conflictingAccepted == 0) ||
               (firstAccepted == 0 && conflictingAccepted == contendersPerVersion));
        assert(insertedCount.load(std::memory_order_relaxed) == 1);

        const auto pending = outbox.Pending();
        assert(pending.size() == 1);
        assert(pending.front().id == eventId);
        assert(pending.front().type == first.type);
        assert(pending.front().destinationPeer == first.destinationPeer);
        assert(pending.front().destinationTopic == first.destinationTopic);
        assert(pending.front().payload == (firstAccepted == contendersPerVersion
            ? first.payload : conflicting.payload));
        assert(outbox.Size() == 1);
    }

    // The single winning immutable envelope must remain the sole identity after
    // replay; a conflicting payload must never become a second accepted event.
    {
        EventOutbox recovered(path);
        const auto pending = recovered.Pending();
        assert(pending.size() == 1);
        assert(pending.front().id == eventId);

        OutboxEvent duplicate = pending.front();
        bool inserted = true;
        assert(recovered.Append(duplicate, &inserted));
        assert(!inserted);

        duplicate.payload = pending.front().payload == first.payload
            ? conflicting.payload : first.payload;
        inserted = true;
        assert(!recovered.Append(duplicate, &inserted));
        assert(!inserted);
        assert(recovered.Size() == 1);
    }

    cleanup();
    return 0;
}
