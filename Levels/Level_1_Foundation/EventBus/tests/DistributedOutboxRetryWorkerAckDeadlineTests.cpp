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
std::filesystem::path MakeJournalPath() {
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
        ("gplatform-outbox-ack-before-deadline-" + std::to_string(nonce) + ".journal");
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
    const auto path = MakeJournalPath();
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
                    return true; // Transport accepted the event; ACK is separate.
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

        // ACK before the persisted ACK deadline must retire the event.
        assert(outbox->Acknowledge(event.id));
        assert(outbox->Size() == 0);

        // Wait beyond the original ACK deadline. The worker must not resend
        // an event whose durable ACK has already been recorded.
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
    return 0;
}
