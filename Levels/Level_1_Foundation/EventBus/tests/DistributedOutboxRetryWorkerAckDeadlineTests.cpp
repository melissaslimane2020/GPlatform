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
std::filesystem::path MakeJournalPath(const char* label) {
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
        (std::string("gplatform-outbox-") + label + "-" + std::to_string(nonce) + ".journal");
}

void RemoveJournal(const std::filesystem::path& path) {
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    auto lockPath = path;
    lockPath += ".lock";
    std::filesystem::remove(lockPath, ignored);
}
}

int main() {
    // ACK before the deadline retires the event and prevents a later retry.
    {
        const auto path = MakeJournalPath("ack-before-deadline");
        auto outbox = std::make_shared<EventOutbox>(path);

        OutboxEvent event;
        event.id = EventId{91001};
        event.type = "distributed.ack.completed";
        event.sequence = 1;
        event.destinationPeer = "ack-test-peer";
        event.destinationTopic = "ack-test-topic";
        assert(outbox->Append(event));

        EventRetryPolicy policy;
        policy.maxAttempts = 3;
        policy.initialDelay = 1ms;
        policy.maxDelay = 1ms;
        policy.jitterRatio = 0.0;

        auto senderLifetime = std::make_shared<int>(1);
        std::atomic_uint32_t sendCalls{0};
        {
            DistributedOutboxRetryWorker worker(
                outbox,
                senderLifetime,
                DistributedOutboxRetryWorker::Sender(
                    [&sendCalls](const OutboxEvent&, std::string&,
                                 std::stop_token,
                                 std::chrono::steady_clock::time_point) {
                        sendCalls.fetch_add(1, std::memory_order_release);
                        return true;
                    }),
                policy,
                300ms,
                DistributedOutboxRetryWorker::Exhausted{},
                1ms);

            const auto sendDeadline = std::chrono::steady_clock::now() + 2s;
            while (sendCalls.load(std::memory_order_acquire) == 0 &&
                   std::chrono::steady_clock::now() < sendDeadline) {
                std::this_thread::sleep_for(1ms);
            }
            assert(sendCalls.load(std::memory_order_acquire) == 1);

            assert(outbox->Acknowledge(event.id));
            assert(outbox->Size() == 0);

            std::this_thread::sleep_for(350ms);
            assert(sendCalls.load(std::memory_order_acquire) == 1);

            const auto snapshot = worker.Snapshot();
            assert(snapshot.attempts == 1);
            assert(snapshot.sent == 1);
            assert(snapshot.sendFailures == 0);
            assert(worker.StopFor(2s));
            assert(!worker.Snapshot().running);
        }

        outbox.reset();
        senderLifetime.reset();
        RemoveJournal(path);
    }

    // A late ACK that arrives after the ACK deadline but before the scheduled
    // retry time must still retire the event and suppress the pending resend.
    {
        const auto path = MakeJournalPath("ack-after-deadline-before-retry");
        auto outbox = std::make_shared<EventOutbox>(path);

        OutboxEvent event;
        event.id = EventId{91002};
        event.type = "distributed.ack.late";
        event.sequence = 2;
        event.destinationPeer = "late-ack-test-peer";
        event.destinationTopic = "late-ack-test-topic";
        assert(outbox->Append(event));

        EventRetryPolicy policy;
        policy.maxAttempts = 3;
        policy.initialDelay = 250ms;
        policy.maxDelay = 250ms;
        policy.jitterRatio = 0.0;

        auto senderLifetime = std::make_shared<int>(2);
        std::atomic_uint32_t sendCalls{0};
        {
            DistributedOutboxRetryWorker worker(
                outbox,
                senderLifetime,
                DistributedOutboxRetryWorker::Sender(
                    [&sendCalls](const OutboxEvent&, std::string&,
                                 std::stop_token,
                                 std::chrono::steady_clock::time_point) {
                        sendCalls.fetch_add(1, std::memory_order_release);
                        return true;
                    }),
                policy,
                80ms,
                DistributedOutboxRetryWorker::Exhausted{},
                1ms);

            const auto sendDeadline = std::chrono::steady_clock::now() + 2s;
            while (sendCalls.load(std::memory_order_acquire) == 0 &&
                   std::chrono::steady_clock::now() < sendDeadline) {
                std::this_thread::sleep_for(1ms);
            }
            assert(sendCalls.load(std::memory_order_acquire) == 1);

            const auto persistedDeadline = std::chrono::steady_clock::now() + 2s;
            std::int64_t ackDeadlineUnixMs = 0;
            std::int64_t nextAttemptAtUnixMs = 0;
            while (std::chrono::steady_clock::now() < persistedDeadline) {
                const auto pending = outbox->Pending();
                if (!pending.empty() && pending.front().ackDeadlineUnixMs > 0) {
                    ackDeadlineUnixMs = pending.front().ackDeadlineUnixMs;
                    nextAttemptAtUnixMs = pending.front().nextAttemptAtUnixMs;
                    break;
                }
                std::this_thread::sleep_for(1ms);
            }
            assert(ackDeadlineUnixMs > 0);
            assert(nextAttemptAtUnixMs > ackDeadlineUnixMs);

            const auto unixNowMs = [] {
                return std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count();
            };
            while (unixNowMs() <= ackDeadlineUnixMs + 10) {
                std::this_thread::sleep_for(1ms);
            }
            assert(unixNowMs() < nextAttemptAtUnixMs);
            assert(outbox->Acknowledge(event.id));
            assert(outbox->Size() == 0);

            std::this_thread::sleep_for(300ms);
            assert(sendCalls.load(std::memory_order_acquire) == 1);

            const auto snapshot = worker.Snapshot();
            assert(snapshot.attempts == 1);
            assert(snapshot.sent == 1);
            assert(snapshot.sendFailures == 0);
            assert(worker.StopFor(2s));
            assert(!worker.Snapshot().running);
        }

        outbox.reset();
        senderLifetime.reset();
        RemoveJournal(path);
    }

    // Stopping the worker while a sender is blocked must request cooperative
    // cancellation, wait for the sender to return, and leave the durable event
    // available for a later worker instance rather than acknowledging it.
    {
        const auto path = MakeJournalPath("stop-cancels-inflight-send");
        auto outbox = std::make_shared<EventOutbox>(path);

        OutboxEvent event;
        event.id = EventId{91003};
        event.type = "distributed.retry.cancel-inflight";
        event.sequence = 3;
        event.destinationPeer = "cancel-test-peer";
        event.destinationTopic = "cancel-test-topic";
        assert(outbox->Append(event));

        EventRetryPolicy policy;
        policy.maxAttempts = 3;
        policy.initialDelay = 10ms;
        policy.maxDelay = 10ms;
        policy.jitterRatio = 0.0;

        auto senderLifetime = std::make_shared<int>(3);
        std::atomic_bool senderEntered{false};
        std::atomic_bool cancellationObserved{false};
        {
            DistributedOutboxRetryWorker worker(
                outbox,
                senderLifetime,
                DistributedOutboxRetryWorker::Sender(
                    [&senderEntered, &cancellationObserved](
                        const OutboxEvent&, std::string&,
                        std::stop_token stop,
                        std::chrono::steady_clock::time_point) {
                        senderEntered.store(true, std::memory_order_release);
                        while (!stop.stop_requested()) {
                            std::this_thread::sleep_for(1ms);
                        }
                        cancellationObserved.store(true, std::memory_order_release);
                        return false;
                    }),
                policy,
                5s,
                DistributedOutboxRetryWorker::Exhausted{},
                1ms);

            const auto enteredDeadline = std::chrono::steady_clock::now() + 2s;
            while (!senderEntered.load(std::memory_order_acquire) &&
                   std::chrono::steady_clock::now() < enteredDeadline) {
                std::this_thread::sleep_for(1ms);
            }
            assert(senderEntered.load(std::memory_order_acquire));

            assert(worker.StopFor(2s));
            assert(cancellationObserved.load(std::memory_order_acquire));
            const auto snapshot = worker.Snapshot();
            assert(!snapshot.running);
            assert(snapshot.attempts == 1);
        }

        // Cancellation is not an ACK: the event remains pending and durable.
        const auto pending = outbox->Pending();
        assert(pending.size() == 1);
        assert(pending.front().id == event.id);
        assert(outbox->Size() == 1);

        outbox.reset();
        senderLifetime.reset();
        RemoveJournal(path);
    }

    return 0;
}
