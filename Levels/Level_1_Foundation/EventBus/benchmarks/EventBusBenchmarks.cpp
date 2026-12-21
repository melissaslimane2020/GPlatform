#include <GPlatform/Events/Events.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <memory>
#include <stdexcept>
#include <numeric>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#include <unistd.h>
#endif

using namespace GPlatform::Events;
using Clock = std::chrono::steady_clock;

namespace {
struct BenchEvent {
    std::uint64_t sequence = 0;
    std::vector<std::byte> payload;
};

struct ProcessSample {
    double cpuSeconds = 0.0;
    std::uint64_t rssBytes = 0;
    std::uint64_t readBytes = 0;
    std::uint64_t writeBytes = 0;
};

std::uint64_t ReadNumberAfter(const std::string& line, const std::string& key) {
    const auto pos = line.find(key);
    if (pos == std::string::npos) return 0;
    std::istringstream input(line.substr(pos + key.size()));
    std::uint64_t value = 0;
    input >> value;
    return value;
}

ProcessSample SampleProcess() {
    ProcessSample sample;
#if defined(_WIN32)
    FILETIME created{}, exited{}, kernel{}, user{};
    if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) {
        ULARGE_INTEGER k{}, u{};
        k.LowPart = kernel.dwLowDateTime; k.HighPart = kernel.dwHighDateTime;
        u.LowPart = user.dwLowDateTime; u.HighPart = user.dwHighDateTime;
        sample.cpuSeconds = static_cast<double>(k.QuadPart + u.QuadPart) / 10'000'000.0;
    }
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb = sizeof(memory);
    if (GetProcessMemoryInfo(GetCurrentProcess(),
            reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)))
        sample.rssBytes = static_cast<std::uint64_t>(memory.WorkingSetSize);
    IO_COUNTERS io{};
    if (GetProcessIoCounters(GetCurrentProcess(), &io)) {
        sample.readBytes = io.ReadTransferCount;
        sample.writeBytes = io.WriteTransferCount;
    }
#else
    rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) == 0) {
        sample.cpuSeconds = static_cast<double>(usage.ru_utime.tv_sec + usage.ru_stime.tv_sec)
            + static_cast<double>(usage.ru_utime.tv_usec + usage.ru_stime.tv_usec) / 1'000'000.0;
        sample.rssBytes = static_cast<std::uint64_t>(usage.ru_maxrss) * 1024u;
    }
    std::ifstream status("/proc/self/status");
    std::string line;
    while (std::getline(status, line))
        if (line.rfind("VmRSS:", 0) == 0) sample.rssBytes = ReadNumberAfter(line, "VmRSS:") * 1024u;
    std::ifstream io("/proc/self/io");
    while (std::getline(io, line)) {
        if (line.rfind("read_bytes:", 0) == 0) sample.readBytes = ReadNumberAfter(line, "read_bytes:");
        if (line.rfind("write_bytes:", 0) == 0) sample.writeBytes = ReadNumberAfter(line, "write_bytes:");
    }
#endif
    return sample;
}

std::uint64_t Percentile(const std::vector<std::uint64_t>& sorted, double p) {
    if (sorted.empty()) return 0;
    const auto index = static_cast<std::size_t>(p * static_cast<double>(sorted.size() - 1));
    return sorted[std::min(index, sorted.size() - 1)];
}

void PrintResult(const std::string& name, std::size_t operations,
                 std::size_t accepted, std::size_t rejected,
                 std::vector<std::uint64_t> latencies,
                 Clock::duration elapsed, ProcessSample before, ProcessSample after) {
    std::sort(latencies.begin(), latencies.end());
    const double seconds = std::chrono::duration<double>(elapsed).count();
    const double cpu = std::max(0.0, after.cpuSeconds - before.cpuSeconds);
    const auto mib = [](std::uint64_t bytes) { return static_cast<double>(bytes) / (1024.0 * 1024.0); };
    std::cout << "scenario=" << name
              << " operations=" << operations
              << " accepted=" << accepted
              << " rejected=" << rejected
              << " throughput_ops_s=" << (seconds > 0 ? static_cast<std::uint64_t>(accepted / seconds) : 0)
              << " p50_ns=" << Percentile(latencies, .50)
              << " p95_ns=" << Percentile(latencies, .95)
              << " p99_ns=" << Percentile(latencies, .99)
              << " max_ns=" << (latencies.empty() ? 0 : latencies.back())
              << " process_cpu_percent=" << std::fixed << std::setprecision(2)
              << (seconds > 0 ? cpu * 100.0 / seconds : 0.0)
              << " rss_delta_mib=" << mib(after.rssBytes > before.rssBytes ? after.rssBytes - before.rssBytes : 0)
              << " io_read_delta_mib=" << mib(after.readBytes > before.readBytes ? after.readBytes - before.readBytes : 0)
              << " io_write_delta_mib=" << mib(after.writeBytes > before.writeBytes ? after.writeBytes - before.writeBytes : 0)
              << '\n';
}

bool RunSync(std::size_t count, std::size_t producers, std::size_t consumers,
             std::size_t payloadBytes, bool burst) {
    EventBus bus;
    std::atomic<std::uint64_t> delivered{0};
    std::vector<EventSubscription> subscriptions;
    subscriptions.reserve(consumers);
    EventSubscriptionOptions subscriptionOptions;
    subscriptionOptions.maxPendingDeliveries = count;
    subscriptionOptions.maxInFlight = 64;
    subscriptionOptions.maxAsyncInFlight = 64;
    for (std::size_t i = 0; i < consumers; ++i)
        subscriptions.push_back(bus.Subscribe<BenchEvent>([&](const BenchEvent&) {
            delivered.fetch_add(1, std::memory_order_relaxed);
        }, subscriptionOptions));

    std::vector<std::vector<std::uint64_t>> localLatencies(producers);
    std::atomic<std::size_t> accepted{0};
    const auto before = SampleProcess();
    const auto started = Clock::now();
    std::vector<std::thread> threads;
    for (std::size_t producer = 0; producer < producers; ++producer) {
        threads.emplace_back([&, producer] {
            auto& samples = localLatencies[producer];
            samples.reserve((count + producers - 1) / producers);
            for (std::size_t i = producer; i < count; i += producers) {
                BenchEvent event;
                event.sequence = static_cast<std::uint64_t>(i);
                event.payload.resize(payloadBytes, std::byte{0x5a});
                const auto begin = Clock::now();
                const auto result = bus.Publish(event);
                const auto end = Clock::now();
                if (result.status == EventStatus::Delivered)
                    accepted.fetch_add(1, std::memory_order_relaxed);
                samples.push_back(static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(end - begin).count()));
                if (!burst && (i % 64u) == 0u) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        });
    }
    for (auto& thread : threads) thread.join();
    const auto elapsed = Clock::now() - started;
    const auto after = SampleProcess();
    std::vector<std::uint64_t> latencies;
    latencies.reserve(count);
    for (auto& samples : localLatencies)
        latencies.insert(latencies.end(), samples.begin(), samples.end());
    const auto acceptedCount = accepted.load(std::memory_order_relaxed);
    PrintResult(std::string("sync_") + (burst ? "burst" : "steady")
        + "_p" + std::to_string(producers) + "_c" + std::to_string(consumers)
        + "_bytes" + std::to_string(payloadBytes),
        count, acceptedCount, count - acceptedCount, std::move(latencies), elapsed, before, after);
    return acceptedCount == count && delivered.load(std::memory_order_relaxed) == count * consumers;
}

bool RunBackpressure(std::size_t count) {
    EventBusConfig config;
    config.workerCount = 1;
    config.queue.capacity = 64;
    config.enqueueTimeout = std::chrono::milliseconds{0};
    EventBus bus(config);
    std::atomic<std::uint64_t> delivered{0};
    std::atomic<std::size_t> completed{0}, accepted{0}, rejected{0};
    std::mutex samplesMutex;
    std::vector<std::uint64_t> latencies;
    latencies.reserve(count);
    EventSubscriptionOptions options;
    options.maxInFlight = 1;
    options.maxAsyncInFlight = 1;
    options.maxPendingDeliveries = 64;
    options.admissionTimeout = std::chrono::milliseconds{0};
    auto subscription = bus.Subscribe<BenchEvent>([&](const BenchEvent&) {
        std::this_thread::sleep_for(std::chrono::microseconds(100));
        delivered.fetch_add(1, std::memory_order_relaxed);
    }, options);
    const auto before = SampleProcess();
    const auto started = Clock::now();
    std::vector<std::thread> producers;
    constexpr std::size_t producerCount = 4;
    for (std::size_t producer = 0; producer < producerCount; ++producer) {
        producers.emplace_back([&, producer] {
            for (std::size_t i = producer; i < count; i += producerCount) {
                BenchEvent event;
                event.sequence = static_cast<std::uint64_t>(i);
                event.payload.resize(256, std::byte{0x5a});
                const auto begin = Clock::now();
                const auto result = bus.PublishAsync(std::move(event), {},
                    [&, begin](const EventResult& completion) {
                        if (completion.status == EventStatus::Delivered) {
                            std::scoped_lock lock(samplesMutex);
                            latencies.push_back(static_cast<std::uint64_t>(
                                std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - begin).count()));
                        }
                        completed.fetch_add(1, std::memory_order_release);
                    });
                if (result.Accepted()) accepted.fetch_add(1, std::memory_order_relaxed);
                else rejected.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }
    for (auto& producer : producers) producer.join();
    const auto admissionFinished = Clock::now();
    const auto deadline = admissionFinished + std::chrono::minutes(2);
    while (completed.load(std::memory_order_acquire) < accepted.load(std::memory_order_relaxed)
           && Clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    const auto elapsed = Clock::now() - started;
    const auto after = SampleProcess();
    const auto acceptedCount = accepted.load(std::memory_order_relaxed);
    const auto rejectedCount = rejected.load(std::memory_order_relaxed);
    PrintResult("async_backpressure_4p_queue64_slow_consumer", count,
        acceptedCount, rejectedCount, std::move(latencies), elapsed, before, after);
    return completed.load(std::memory_order_acquire) == acceptedCount
        && delivered.load(std::memory_order_relaxed) == acceptedCount
        && rejectedCount > 0;
}

bool RunRetry(std::size_t count, std::size_t payloadBytes) {
    EventBus bus;
    std::atomic<std::uint64_t> delivered{0};
    auto attempts = std::make_unique<std::atomic<std::uint32_t>[]>(count);
    EventSubscriptionOptions options;
    options.consumerId = "benchmark.retry.consumer";
    options.retryPolicy = EventRetryPolicy{2, std::chrono::milliseconds{0},
        std::chrono::milliseconds{0}, 1.0, 0.0};
    auto subscription = bus.Subscribe<BenchEvent>([&](const BenchEvent& event) {
        if (attempts[event.sequence].fetch_add(1, std::memory_order_relaxed) == 0)
            throw std::runtime_error("intentional first-attempt failure");
        delivered.fetch_add(1, std::memory_order_relaxed);
    }, options);
    const auto before = SampleProcess();
    const auto started = Clock::now();
    std::vector<std::uint64_t> latencies;
    latencies.reserve(count);
    std::size_t accepted = 0;
    for (std::size_t i = 0; i < count; ++i) {
        BenchEvent event;
        event.sequence = static_cast<std::uint64_t>(i);
        event.payload.resize(payloadBytes, std::byte{0x5a});
        const auto begin = Clock::now();
        const auto result = bus.Publish(event);
        latencies.push_back(static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - begin).count()));
        if (result.status == EventStatus::Delivered) ++accepted;
    }
    const auto elapsed = Clock::now() - started;
    const auto after = SampleProcess();
    PrintResult("sync_retry_once_bytes" + std::to_string(payloadBytes), count,
        accepted, count - accepted, std::move(latencies), elapsed, before, after);
    return accepted == count && delivered.load(std::memory_order_relaxed) == count;
}

bool RunAsync(std::size_t count, std::size_t producers, std::size_t consumers,
              std::size_t payloadBytes, bool burst) {
    EventBusConfig config;
    config.workerCount = std::min<std::size_t>(8, std::max<std::size_t>(2, std::thread::hardware_concurrency()));
    config.queue.capacity = std::max<std::size_t>(8192, count);
    EventBus bus(config);
    std::atomic<std::uint64_t> delivered{0};
    std::atomic<std::size_t> completed{0}, accepted{0}, rejected{0};
    std::mutex samplesMutex;
    std::vector<std::uint64_t> latencies;
    latencies.reserve(count);
    std::vector<EventSubscription> subscriptions;
    subscriptions.reserve(consumers);
    EventSubscriptionOptions subscriptionOptions;
    subscriptionOptions.maxPendingDeliveries = count;
    subscriptionOptions.maxInFlight = 64;
    subscriptionOptions.maxAsyncInFlight = 64;
    for (std::size_t i = 0; i < consumers; ++i)
        subscriptions.push_back(bus.Subscribe<BenchEvent>([&](const BenchEvent&) {
            delivered.fetch_add(1, std::memory_order_relaxed);
        }, subscriptionOptions));

    const auto before = SampleProcess();
    const auto started = Clock::now();
    std::vector<std::thread> threads;
    for (std::size_t producer = 0; producer < producers; ++producer) {
        threads.emplace_back([&, producer] {
            for (std::size_t i = producer; i < count; i += producers) {
                BenchEvent event;
                event.sequence = static_cast<std::uint64_t>(i);
                event.payload.resize(payloadBytes, std::byte{0x5a});
                const auto begin = Clock::now();
                auto result = bus.PublishAsync(std::move(event), {},
                    [&, begin](const EventResult& completion) {
                        const auto end = Clock::now();
                        if (completion.status == EventStatus::Delivered) {
                            std::scoped_lock lock(samplesMutex);
                            latencies.push_back(static_cast<std::uint64_t>(
                                std::chrono::duration_cast<std::chrono::nanoseconds>(end - begin).count()));
                        }
                        completed.fetch_add(1, std::memory_order_release);
                    });
                if (result.Accepted()) accepted.fetch_add(1, std::memory_order_relaxed);
                else rejected.fetch_add(1, std::memory_order_relaxed);
                if (!burst && (i % 64u) == 0u) std::this_thread::yield();
            }
        });
    }
    for (auto& thread : threads) thread.join();
    const auto admissionFinished = Clock::now();
    const auto deadline = admissionFinished + std::chrono::minutes(5);
    while (completed.load(std::memory_order_acquire) < accepted.load(std::memory_order_relaxed)
           && Clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    const auto elapsed = Clock::now() - started;
    const auto after = SampleProcess();
    const auto acceptedCount = accepted.load(std::memory_order_relaxed);
    const auto rejectedCount = rejected.load(std::memory_order_relaxed);
    PrintResult(std::string("async_") + (burst ? "burst" : "steady")
        + "_p" + std::to_string(producers) + "_c" + std::to_string(consumers)
        + "_bytes" + std::to_string(payloadBytes),
        count, acceptedCount, rejectedCount, std::move(latencies), elapsed, before, after);
    const bool drained = completed.load(std::memory_order_acquire) == acceptedCount;
    return drained && delivered.load(std::memory_order_relaxed) == acceptedCount * consumers;
}
} // namespace

int main(int argc, char** argv) {
    const std::size_t count = argc > 1
        ? static_cast<std::size_t>(std::strtoull(argv[1], nullptr, 10)) : 10000;
    if (count == 0 || count > 65536) {
        std::cerr << "event count must be in [1,65536]\n";
        return 2;
    }

    std::cout << "benchmark=GPlatform.EventBus.ProductWorkloads"
              << " event_count_per_scenario=" << count
              << " hardware_threads=" << std::thread::hardware_concurrency()
              << " latency_scope=publish_to_delivery_completion\n";
    bool success = true;
    success = RunRetry(count, 1024) && success;
    success = RunBackpressure(std::min<std::size_t>(count, 8192)) && success;
    constexpr std::size_t payloads[] = {64, 1024, 16384};
    constexpr std::size_t producerCounts[] = {1, 4};
    constexpr std::size_t consumerCounts[] = {1, 4};
    for (const auto payload : payloads) {
        for (const auto producers : producerCounts) {
            for (const auto consumers : consumerCounts) {
                success = RunSync(count, producers, consumers, payload, false) && success;
                success = RunSync(count, producers, consumers, payload, true) && success;
                success = RunAsync(count, producers, consumers, payload, false) && success;
                success = RunAsync(count, producers, consumers, payload, true) && success;
            }
        }
    }
    return success ? 0 : 3;
}
