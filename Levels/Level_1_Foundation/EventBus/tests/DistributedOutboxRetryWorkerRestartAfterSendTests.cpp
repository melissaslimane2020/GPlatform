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

namespace {
std::int64_t UnixMillis() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

void WaitUntil(const auto& predicate, std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!predicate() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(1ms);
    }
    assert(predicate());
}
}

int main() {
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::temp_directory_path() /
        ("gplatform-outbox-restart-after-send-" + std::to_string(nonce) + ".journal");
    const auto cleanup = [&] {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        auto lockPath = path;
        lockPath += ".lock";
        std::filesystem::remove(lockPath, ignored);
    };

    constexpr EventId eventId{0xA11CE};
    OutboxEvent event;
    event.id = eventId;
    event.type = "distributed.retry.restart.after.send";
    event.sequence = 1;
    event.destinationPeer = "restart-peer";
    event.destinationTopic = "restart-topic";

    EventRetryPolicy policy;
    policy.maxAttempts = 4;
    policy.initialDelay = 1ms;
    policy.maxDelay = 1ms;
    policy.jitterRatio = 0.0;

    // The first process completes its transport send but exits without an ACK.
    // The ACK deadline and retry schedule must remain in the journal.
    {
        auto outbox = std::make_shared<EventOutbox>(path);
        assert(outbox->Append(event));
        auto senderLifetime = std::make_shared<int>(1);
        std::atomic_uint32_t sends{0};
        {
            DistributedOutboxRetryWorker worker(
                outbox,
                senderLifetime,
                DistributedOutboxRetryWorker::Sender(
                    [&sends](const OutboxEvent&, std::string&,
                             std::stop_token,
                             std::chrono::steady_clock::time_point) {
                        sends.fetch_add(1, std::memory_order_release);
                        return true;
                    }),
                policy,
                80ms,
                DistributedOutboxRetryWorker::Exhausted{},
                1ms);

            WaitUntil([&] { return sends.load(std::memory_order_acquire) == 1; }, 2s);
            WaitUntil([&] {
                const auto pending = outbox->Pending();
                return pending.size() == 1 && pending.front().ackDeadlineUnixMs > 0;
            }, 2s);

            const auto pending = outbox->Pending();
            assert(pending.size() == 1);
            assert(pending.front().retryAttempts == 1);
            assert(pending.front().ackDeadlineUnixMs > UnixMillis());
            assert(worker.StopFor(2s));
        }
        senderLifetime.reset();
        outbox.reset();
    }

    // A new process instance replays the same event and waits for the durable
    // retry eligibility instead of treating the previous successful send as ACK.
    {
        auto recovered = std::make_shared<EventOutbox>(path);
        const auto durable = recovered->Pending();
        assert(durable.size() == 1);
        assert(durable.front().id == eventId);
        assert(durable.front().retryAttempts == 1);
        assert(durable.front().ackDeadlineUnixMs > 0);
        assert(durable.front().nextAttemptAtUnixMs >= durable.front().ackDeadlineUnixMs);

        auto senderLifetime = std::make_shared<int>(2);
        std::atomic_uint32_t resendCalls{0};
        {
            DistributedOutboxRetryWorker worker(
                recovered,
                senderLifetime,
                DistributedOutboxRetryWorker::Sender(
                    [&resendCalls](const OutboxEvent&, std::string&,
                                   std::stop_token,
                                   std::chrono::steady_clock::time_point) {
                        resendCalls.fetch_add(1, std::memory_order_release);
                        return true;
                    }),
                policy,
                80ms,
                DistributedOutboxRetryWorker::Exhausted{},
                1ms);

            WaitUntil([&] {
                return resendCalls.load(std::memory_order_acquire) >= 1;
            }, 2s);
            assert(worker.Snapshot().sent >= 1);
            assert(recovered->Acknowledge(eventId));
            assert(recovered->Size() == 0);
            assert(worker.StopFor(2s));
        }
        senderLifetime.reset();
        recovered.reset();
    }

    // ACK is the only operation that retires the event across restart.
    {
        EventOutbox reopened(path);
        assert(reopened.Size() == 0);
        assert(reopened.Pending().empty());
    }

    cleanup();
    return 0;
}
