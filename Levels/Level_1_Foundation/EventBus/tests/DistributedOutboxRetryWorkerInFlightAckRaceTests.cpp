#include <GPlatform/Events/DistributedOutboxRetryWorker.hpp>

#include <atomic>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <future>
#include <memory>
#include <string>
#include <thread>

using namespace GPlatform::Events;
using namespace std::chrono_literals;

int main() {
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::temp_directory_path() /
        ("gplatform-outbox-inflight-ack-race-" + std::to_string(nonce) + ".journal");
    const auto cleanup = [&] {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        auto lockPath = path;
        lockPath += ".lock";
        std::filesystem::remove(lockPath, ignored);
    };

    constexpr EventId eventId{0xACCE551};
    auto outbox = std::make_shared<EventOutbox>(path);
    OutboxEvent event;
    event.id = eventId;
    event.type = "distributed.ack.inflight-race";
    event.sequence = 17;
    event.destinationPeer = "inflight-ack-peer";
    event.destinationTopic = "inflight-ack-topic";
    assert(outbox->Append(event));

    EventRetryPolicy policy;
    policy.maxAttempts = 4;
    policy.initialDelay = 5ms;
    policy.maxDelay = 5ms;
    policy.jitterRatio = 0.0;

    auto senderLifetime = std::make_shared<int>(1);
    std::promise<void> senderEnteredPromise;
    auto senderEntered = senderEnteredPromise.get_future();
    std::promise<void> releaseSenderPromise;
    auto releaseSender = releaseSenderPromise.get_future().share();
    std::atomic_uint32_t sendCalls{0};

    {
        DistributedOutboxRetryWorker worker(
            outbox,
            senderLifetime,
            DistributedOutboxRetryWorker::Sender(
                [&](const OutboxEvent& sentEvent, std::string& error,
                    std::stop_token stop,
                    std::chrono::steady_clock::time_point) {
                    assert(sentEvent.id == eventId);
                    sendCalls.fetch_add(1, std::memory_order_release);
                    senderEnteredPromise.set_value();
                    while (!stop.stop_requested() &&
                           releaseSender.wait_for(1ms) != std::future_status::ready) {
                    }
                    error = "transport completion raced with a peer ACK";
                    return false;
                }),
            policy,
            100ms,
            DistributedOutboxRetryWorker::Exhausted{},
            1ms);

        assert(senderEntered.wait_for(2s) == std::future_status::ready);

        // The peer ACK wins while the local transport callback is still in
        // flight. Its durable tombstone must prevent the callback's later
        // failure path from scheduling the acknowledged event again.
        assert(outbox->Acknowledge(eventId));
        assert(outbox->Size() == 0);
        releaseSenderPromise.set_value();

        const auto completionDeadline = std::chrono::steady_clock::now() + 2s;
        while (worker.Snapshot().sendFailures == 0 &&
               std::chrono::steady_clock::now() < completionDeadline) {
            std::this_thread::sleep_for(1ms);
        }
        assert(worker.Snapshot().sendFailures == 1);
        assert(worker.StopFor(2s));
        assert(sendCalls.load(std::memory_order_acquire) == 1);
        assert(outbox->Pending().empty());
        assert(outbox->Size() == 0);
    }

    // Recovery must retain the ACK tombstone; a late retry callback must not
    // be able to resurrect this identity as a fresh Outbox event.
    outbox.reset();
    {
        EventOutbox recovered(path);
        assert(recovered.Size() == 0);
        assert(recovered.Pending().empty());
        assert(recovered.Acknowledge(eventId));
        assert(!recovered.Append(event));
    }

    senderLifetime.reset();
    cleanup();
    return 0;
}
