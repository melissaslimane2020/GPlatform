#include <GPlatform/Events/DistributedOutboxRetryWorker.hpp>
#include "BenchmarkProcessMetrics.hpp"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <iostream>
#include <memory>
#include <thread>

using namespace GPlatform::Events;
using Clock = std::chrono::steady_clock;

int main() {
    const auto path = std::filesystem::temp_directory_path()
        / ("gplatform-outbox-retry-" + std::to_string(Clock::now().time_since_epoch().count()) + ".journal");
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    auto outbox = std::make_shared<EventOutbox>(path);
    OutboxEvent event;
    event.id = EventId{1};
    event.type = "benchmark.retry";
    event.source = "outbox-retry-benchmark";
    event.payload.resize(512, std::byte{0x5a});
    if (!outbox->Append(std::move(event))) return 2;

    auto senderLifetime = std::make_shared<int>(1);
    std::atomic<std::uint64_t> calls{0};
    DistributedOutboxRetryWorker::Sender sender =
        [&](const OutboxEvent&, std::string& error, std::stop_token,
            Clock::time_point) {
            const auto attempt = calls.fetch_add(1, std::memory_order_relaxed);
            if (attempt == 0) {
                error = "intentional first-send failure";
                return false;
            }
            return true;
        };
    EventRetryPolicy policy{3, std::chrono::milliseconds{1},
        std::chrono::milliseconds{1}, 1.0, 0.0};
    const auto processBefore = Benchmarks::CaptureProcessMetrics();
    const auto started = Clock::now();
    auto worker = std::make_shared<DistributedOutboxRetryWorker>(
        outbox, senderLifetime, std::move(sender), policy,
        std::chrono::milliseconds{250}, DistributedOutboxRetryWorker::Exhausted{},
        std::chrono::milliseconds{1});

    const auto deadline = started + std::chrono::seconds(10);
    while (outbox->Size() != 0 && Clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    const auto elapsed = Clock::now() - started;
    worker->StopFor(std::chrono::seconds(2));
    const auto snapshot = worker->Snapshot();
    const bool completed = outbox->Size() == 0 && snapshot.sent == 1
        && snapshot.sendFailures >= 1 && calls.load(std::memory_order_relaxed) >= 2;
    std::cout << "scenario=durable_outbox_retry"
              << " sender_calls=" << calls.load()
              << " attempts=" << snapshot.attempts
              << " sent=" << snapshot.sent
              << " send_failures=" << snapshot.sendFailures
              << " remaining_outbox=" << outbox->Size()
              << " elapsed_ms=" << std::chrono::duration<double, std::milli>(elapsed).count()
              << " storage_healthy=" << (snapshot.storageHealthy ? 1 : 0)
              << " transport_healthy=" << (snapshot.transportHealthy ? 1 : 0) << '\n';
    const auto processAfter = Benchmarks::CaptureProcessMetrics();
    Benchmarks::PrintProcessMetricDelta(processBefore, processAfter,
        std::chrono::duration<double>(elapsed).count());
    std::cout << '\n';
    worker.reset();
    outbox.reset();
    std::filesystem::remove(path, ignored);
    return completed ? 0 : 3;
}
