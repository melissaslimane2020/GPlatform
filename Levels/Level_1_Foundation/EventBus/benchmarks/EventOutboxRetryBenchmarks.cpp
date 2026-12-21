#include <GPlatform/Events/DistributedOutboxRetryWorker.hpp>
#include "BenchmarkProcessMetrics.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace GPlatform::Events;
using Clock = std::chrono::steady_clock;

int main(int argc, char** argv) {
    const std::size_t count = argc > 1
        ? static_cast<std::size_t>(std::stoull(argv[1])) : 1000;
    if (count == 0 || count > 10000) {
        std::cerr << "event count must be in [1,10000]\n";
        return 2;
    }

    const auto path = std::filesystem::temp_directory_path()
        / ("gplatform-outbox-retry-" + std::to_string(Clock::now().time_since_epoch().count()) + ".journal");
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    auto outbox = std::make_shared<EventOutbox>(path);
    auto attempts = std::make_unique<std::atomic<std::uint32_t>[]>(count);
    std::vector<Clock::time_point> enqueuedAt(count);
    for (std::size_t i = 0; i < count; ++i) {
        OutboxEvent event;
        event.id = EventId{static_cast<std::uint64_t>(i + 1)};
        event.type = "benchmark.retry";
        event.source = "outbox-retry-benchmark";
        event.payload.resize(512, std::byte{0x5a});
        enqueuedAt[i] = Clock::now();
        if (!outbox->Append(std::move(event))) return 3;
    }

    auto senderLifetime = std::make_shared<int>(1);
    std::atomic<std::uint64_t> calls{0};
    std::mutex latencyMutex;
    std::vector<std::uint64_t> deliveryLatency;
    deliveryLatency.reserve(count);
    DistributedOutboxRetryWorker::Sender sender =
        [&, outbox](const OutboxEvent& event, std::string& error, std::stop_token,
            Clock::time_point) {
            const auto index = static_cast<std::size_t>(event.id.value - 1);
            calls.fetch_add(1, std::memory_order_relaxed);
            if (attempts[index].fetch_add(1, std::memory_order_relaxed) == 0) {
                error = "intentional first-send failure";
                return false;
            }
            const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
                Clock::now() - enqueuedAt[index]).count();
            if (!outbox->Acknowledge(event.id)) {
                error = "benchmark acknowledgement could not be committed";
                return false;
            }
            {
                std::scoped_lock lock(latencyMutex);
                deliveryLatency.push_back(static_cast<std::uint64_t>(elapsed));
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

    const auto deadline = started + std::chrono::seconds(30);
    while (outbox->Size() != 0 && Clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    const auto elapsed = Clock::now() - started;
    worker->StopFor(std::chrono::seconds(2));
    const auto snapshot = worker->Snapshot();
    const auto processAfter = Benchmarks::CaptureProcessMetrics();
    std::sort(deliveryLatency.begin(), deliveryLatency.end());
    const auto percentile = [&](double p) -> std::uint64_t {
        if (deliveryLatency.empty()) return 0;
        return deliveryLatency[static_cast<std::size_t>(
            p * static_cast<double>(deliveryLatency.size() - 1))];
    };
    const double seconds = std::chrono::duration<double>(elapsed).count();
    const bool completed = outbox->Size() == 0 && snapshot.sent == count
        && snapshot.sendFailures >= count && calls.load(std::memory_order_relaxed) >= count * 2
        && deliveryLatency.size() == count;
    std::cout << "scenario=durable_outbox_retry"
              << " events=" << count
              << " sender_calls=" << calls.load()
              << " attempts=" << snapshot.attempts
              << " sent=" << snapshot.sent
              << " send_failures=" << snapshot.sendFailures
              << " remaining_outbox=" << outbox->Size()
              << " throughput_events_s=" << (seconds > 0
                  ? static_cast<std::uint64_t>(count / seconds) : 0)
              << " p50_ns=" << percentile(.50)
              << " p95_ns=" << percentile(.95)
              << " p99_ns=" << percentile(.99)
              << " storage_healthy=" << (snapshot.storageHealthy ? 1 : 0)
              << " transport_healthy=" << (snapshot.transportHealthy ? 1 : 0);
    Benchmarks::PrintProcessMetricDelta(processBefore, processAfter, seconds);
    std::cout << '\n';
    worker.reset();
    outbox.reset();
    std::filesystem::remove(path, ignored);
    return completed ? 0 : 4;
}
