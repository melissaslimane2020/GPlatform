#include <GPlatform/Events/DistributedOutboxRetryWorker.hpp>

#include <atomic>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>

using namespace GPlatform::Events;
using namespace std::chrono_literals;

int main() {
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::temp_directory_path() /
        ("gplatform-outbox-deadline-cancel-" + std::to_string(nonce) + ".journal");
    const auto cleanup = [&] {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        auto lockPath = path;
        lockPath += ".lock";
        std::filesystem::remove(lockPath, ignored);
    };

    auto outbox = std::make_shared<EventOutbox>(path);
    OutboxEvent event;
    event.id = EventId{0xD3AD11};
    event.type = "distributed.retry.deadline-cancellation";
    event.sequence = 1;
    event.destinationPeer = "deadline-cancel-peer";
    event.destinationTopic = "deadline-cancel-topic";
    assert(outbox->Append(event));

    EventRetryPolicy policy;
    policy.maxAttempts = 1;
    policy.initialDelay = 5ms;
    policy.maxDelay = 5ms;
    policy.jitterRatio = 0.0;

    auto senderLifetime = std::make_shared<int>(1);
    std::atomic_bool senderEntered{false};
    std::atomic_bool deadlineCancellationObserved{false};
    std::atomic_uint32_t sendCalls{0};

    {
        DistributedOutboxRetryWorker worker(
            outbox,
            senderLifetime,
            DistributedOutboxRetryWorker::Sender(
                [&](const OutboxEvent&, std::string& error, std::stop_token stop,
                    std::chrono::steady_clock::time_point deadline) {
                    sendCalls.fetch_add(1, std::memory_order_release);
                    senderEntered.store(true, std::memory_order_release);
                    while (!stop.stop_requested() &&
                           std::chrono::steady_clock::now() < deadline) {
                        std::this_thread::sleep_for(1ms);
                    }
                    deadlineCancellationObserved.store(stop.stop_requested(),
                                                       std::memory_order_release);
                    error = "sender observed its ACK deadline cancellation";
                    return false;
                }),
            policy,
            40ms,
            DistributedOutboxRetryWorker::Exhausted{},
            1ms);

        const auto enteredDeadline = std::chrono::steady_clock::now() + 2s;
        while (!senderEntered.load(std::memory_order_acquire) &&
               std::chrono::steady_clock::now() < enteredDeadline) {
            std::this_thread::sleep_for(1ms);
        }
        assert(senderEntered.load(std::memory_order_acquire));

        const auto cancelledDeadline = std::chrono::steady_clock::now() + 2s;
        while (!deadlineCancellationObserved.load(std::memory_order_acquire) &&
               std::chrono::steady_clock::now() < cancelledDeadline) {
            std::this_thread::sleep_for(1ms);
        }
        assert(deadlineCancellationObserved.load(std::memory_order_acquire));

        const auto failureDeadline = std::chrono::steady_clock::now() + 2s;
        while (worker.Snapshot().sendFailures == 0 &&
               std::chrono::steady_clock::now() < failureDeadline) {
            std::this_thread::sleep_for(1ms);
        }
        const auto snapshot = worker.Snapshot();
        assert(snapshot.attempts == 1);
        assert(snapshot.sendFailures == 1);
        assert(snapshot.sent == 0);
        assert(sendCalls.load(std::memory_order_acquire) == 1);
        assert(worker.StopFor(2s));
        assert(!worker.Snapshot().running);
    }

    // A deadline cancellation is a failed transport attempt, not an ACK.
    const auto pending = outbox->Pending();
    assert(pending.size() == 1);
    assert(pending.front().id == event.id);
    assert(pending.front().retryAttempts == 1);

    outbox.reset();
    senderLifetime.reset();
    cleanup();
    return 0;
}
