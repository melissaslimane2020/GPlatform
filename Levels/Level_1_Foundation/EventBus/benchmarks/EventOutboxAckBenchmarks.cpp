#include <GPlatform/Events/EventOutbox.hpp>
#include "BenchmarkProcessMetrics.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

using namespace GPlatform::Events;
using Clock = std::chrono::steady_clock;

int main(int argc, char** argv) {
    const std::size_t count = argc > 1
        ? static_cast<std::size_t>(std::stoull(argv[1])) : 20000;
    if (count == 0 || count > 250000) {
        std::cerr << "event count must be in [1,250000]\n";
        return 2;
    }

    const auto path = std::filesystem::temp_directory_path()
        / "gplatform-outbox-ack-benchmark.journal";
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    std::vector<std::uint64_t> appendLatency, ackLatency;
    appendLatency.reserve(count);
    ackLatency.reserve(count);
    std::size_t acknowledged = 0;
    const auto processBefore = Benchmarks::CaptureProcessMetrics();
    const auto started = Clock::now();
    std::uint64_t journalBytes = 0;
    {
        EventOutbox outbox(path);
        for (std::size_t i = 0; i < count; ++i) {
            OutboxEvent event;
            event.id = EventId{static_cast<std::uint64_t>(i + 1)};
            event.type = "benchmark.durable";
            event.source = "outbox-ack-benchmark";
            event.schemaVersion = 1;
            event.payload.resize(512, std::byte{0x5a});
            auto begin = Clock::now();
            if (!outbox.Append(std::move(event))) return 3;
            appendLatency.push_back(static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - begin).count()));
            begin = Clock::now();
            if (!outbox.Acknowledge(EventId{static_cast<std::uint64_t>(i + 1)})) return 4;
            ackLatency.push_back(static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - begin).count()));
            ++acknowledged;
        }
        std::string error;
        if (!outbox.CompactRetention(error)) {
            std::cerr << error << '\n';
            return 5;
        }
        journalBytes = outbox.MaintenanceMetrics().journalBytes;
    }

    const auto recoveryStart = Clock::now();
    bool recoveredEmpty = false;
    {
        EventOutbox recovered(path);
        recoveredEmpty = recovered.Size() == 0;
    }
    const auto recoveryElapsed = Clock::now() - recoveryStart;
    const auto elapsed = Clock::now() - started;
    const auto processAfter = Benchmarks::CaptureProcessMetrics();
    const auto percentile = [](std::vector<std::uint64_t>& samples, double p) {
        std::sort(samples.begin(), samples.end());
        return samples[static_cast<std::size_t>(p * static_cast<double>(samples.size() - 1))];
    };
    const double seconds = std::chrono::duration<double>(elapsed).count();
    std::cout << "scenario=durable_outbox_append_ack_compact_reopen"
              << " events=" << acknowledged
              << " throughput_events_s=" << (seconds > 0
                  ? static_cast<std::uint64_t>(acknowledged / seconds) : 0)
              << " append_p50_ns=" << percentile(appendLatency, .50)
              << " append_p95_ns=" << percentile(appendLatency, .95)
              << " append_p99_ns=" << percentile(appendLatency, .99)
              << " ack_p50_ns=" << percentile(ackLatency, .50)
              << " ack_p95_ns=" << percentile(ackLatency, .95)
              << " ack_p99_ns=" << percentile(ackLatency, .99)
              << " recovery_ms=" << std::chrono::duration<double, std::milli>(recoveryElapsed).count()
              << " journal_bytes=" << journalBytes
              << " recovered_empty=" << (recoveredEmpty ? 1 : 0);
    Benchmarks::PrintProcessMetricDelta(processBefore, processAfter, seconds);
    std::cout << '\n';
    std::filesystem::remove(path, ignored);
    return acknowledged == count && recoveredEmpty ? 0 : 6;
}
