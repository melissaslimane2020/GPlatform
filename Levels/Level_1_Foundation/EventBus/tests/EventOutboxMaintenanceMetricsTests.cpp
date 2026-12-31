#include <GPlatform/Events/EventOutbox.hpp>

#include <cassert>
#include <filesystem>
#include <string>
#include <atomic>
#include <thread>
#include <vector>

using namespace GPlatform::Events;

int main() {
    const auto path = std::filesystem::temp_directory_path() /
        "gplatform-event-outbox-maintenance-metrics-tests.journal";
    std::error_code ec;
    std::filesystem::remove(path, ec);

    const EventId pendingId{9401};
    const EventId acknowledgedId{9402};

    {
        EventOutbox outbox(path);
        OutboxEvent pending;
        pending.id = pendingId;
        pending.type = "maintenance.pending";
        pending.payload = {std::byte{0x11}, std::byte{0x22}};

        OutboxEvent acknowledged;
        acknowledged.id = acknowledgedId;
        acknowledged.type = "maintenance.acknowledged";

        assert(outbox.Append(pending));
        assert(outbox.Append(acknowledged));
        assert(outbox.RecordAttempt(pendingId, 100, 150, 175));
        assert(outbox.ScheduleRetry(pendingId, 200, "temporary transport failure"));
        assert(outbox.Acknowledge(acknowledgedId));

        const auto before = outbox.MaintenanceMetrics();
        assert(before.acknowledgementsSinceCompaction == 1);
        assert(before.compactions == 0);
        assert(before.retainedEventIdentities == 2);

        std::string error;
        assert(outbox.CompactRetention(error));
        assert(error.empty());
        assert(outbox.RetentionCompactionHealthy());

        const auto after = outbox.MaintenanceMetrics();
        assert(after.compactions == 1);
        assert(after.acknowledgementsSinceCompaction == 0);
        assert(after.retainedEventIdentities == 2);
        assert(after.journalBytes > 0);

        const auto snapshot = outbox.Pending();
        assert(snapshot.size() == 1);
        assert(snapshot.front().id == pendingId);
        assert(snapshot.front().retryAttempts == 1);
        assert(snapshot.front().lastAttemptAtUnixMs == 100);
        assert(snapshot.front().ackDeadlineUnixMs == 0);
        assert(snapshot.front().nextAttemptAtUnixMs == 200);
        assert(snapshot.front().lastError == "temporary transport failure");
    }

    {
        EventOutbox recovered(path);
        const auto snapshot = recovered.Pending();
        assert(snapshot.size() == 1);
        assert(snapshot.front().id == pendingId);
        assert(snapshot.front().retryAttempts == 1);
        assert(snapshot.front().nextAttemptAtUnixMs == 200);
        assert(snapshot.front().lastError == "temporary transport failure");

        // Compaction must preserve the acknowledged identity as a tombstone.
        OutboxEvent duplicate;
        duplicate.id = acknowledgedId;
        duplicate.type = "maintenance.acknowledged";
        assert(!recovered.Append(duplicate));

        assert(recovered.Acknowledge(pendingId));
        const auto metrics = recovered.MaintenanceMetrics();
        assert(metrics.acknowledgementsSinceCompaction == 1);
        assert(metrics.retainedEventIdentities == 2);
    }

    {
        EventOutbox recovered(path);
        assert(recovered.Size() == 0);
        OutboxEvent duplicatePending;
        duplicatePending.id = pendingId;
        duplicatePending.type = "maintenance.pending";
        OutboxEvent duplicateAcknowledged;
        duplicateAcknowledged.id = acknowledgedId;
        duplicateAcknowledged.type = "maintenance.acknowledged";
        assert(!recovered.Append(duplicatePending));
        assert(!recovered.Append(duplicateAcknowledged));
    }


    // Concurrent maintenance readers must observe internally consistent snapshots
    // while independent producers append and acknowledge durable records.
    const auto concurrentPath = std::filesystem::temp_directory_path() /
        "gplatform-event-outbox-maintenance-metrics-concurrent.journal";
    std::filesystem::remove(concurrentPath, ec);
    {
        EventOutbox concurrent(concurrentPath);
        constexpr std::uint64_t producerCount = 4;
        constexpr std::uint64_t eventsPerProducer = 32;
        std::atomic_bool start{false};
        std::atomic_bool finished{false};
        std::atomic_uint64_t observations{0};
        std::thread observer([&] {
            while (!start.load(std::memory_order_acquire)) {
                std::this_thread::yield();
            }
            do {
                const auto metrics = concurrent.MaintenanceMetrics();
                assert(metrics.compactions == 0);
                assert(metrics.acknowledgementsSinceCompaction <=
                       producerCount * eventsPerProducer);
                assert(metrics.retainedEventIdentities <=
                       producerCount * eventsPerProducer);
                ++observations;
            } while (!finished.load(std::memory_order_acquire));
        });

        std::vector<std::thread> producers;
        for (std::uint64_t producer = 0; producer < producerCount; ++producer) {
            producers.emplace_back([&, producer] {
                while (!start.load(std::memory_order_acquire)) {
                    std::this_thread::yield();
                }
                for (std::uint64_t index = 0; index < eventsPerProducer; ++index) {
                    OutboxEvent item;
                    item.id = EventId{9500 + producer * eventsPerProducer + index};
                    item.type = "maintenance.concurrent";
                    item.producerId = "producer-" + std::to_string(producer);
                    assert(concurrent.Append(item));
                    assert(concurrent.Acknowledge(item.id));
                }
            });
        }

        start.store(true, std::memory_order_release);
        for (auto& producer : producers) {
            producer.join();
        }
        finished.store(true, std::memory_order_release);
        observer.join();

        const auto metrics = concurrent.MaintenanceMetrics();
        assert(observations.load() > 0);
        assert(concurrent.Size() == 0);
        assert(metrics.compactions == 0);
        assert(metrics.acknowledgementsSinceCompaction ==
               producerCount * eventsPerProducer);
        assert(metrics.retainedEventIdentities ==
               producerCount * eventsPerProducer);
        assert(metrics.journalBytes > 0);
        assert(concurrent.RetentionCompactionHealthy());
    }
    {
        EventOutbox recovered(concurrentPath);
        assert(recovered.Size() == 0);
        const auto metrics = recovered.MaintenanceMetrics();
        assert(metrics.retainedEventIdentities ==
               4u * 32u);
        for (std::uint64_t id = 9500; id < 9500 + 4u * 32u; ++id) {
            OutboxEvent duplicate;
            duplicate.id = EventId{id};
            duplicate.type = "maintenance.concurrent";
            assert(!recovered.Append(duplicate));
        }
    }
    std::filesystem::remove(concurrentPath, ec);

    std::filesystem::remove(path, ec);
    return 0;
}
