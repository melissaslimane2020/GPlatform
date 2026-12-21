#include <GPlatform/Events/EventJournal.hpp>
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
        std::cerr << "record count must be in [1,250000]\n";
        return 2;
    }
    const auto processBefore = Benchmarks::CaptureProcessMetrics();
    const auto path = std::filesystem::temp_directory_path()
        / ("gplatform-event-journal-benchmark-" + std::to_string(
            Clock::now().time_since_epoch().count()) + ".journal");
    const std::vector<std::byte> payload(512, std::byte{0x5a});
    std::vector<std::uint64_t> appendLatency;
    appendLatency.reserve(count);
    std::uint64_t lastSequence = 0;
    const auto appendStart = Clock::now();
    {
        EventJournal journal(path);
        for (std::size_t i = 0; i < count; ++i) {
            const auto begin = Clock::now();
            const auto status = journal.AppendDetailed("benchmark.event", payload, &lastSequence);
            appendLatency.push_back(static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - begin).count()));
            if (status != JournalAppendStatus::Committed) {
                std::cerr << "journal append did not commit at record " << i << '\n';
                std::filesystem::remove(path);
                return 3;
            }
        }
    }
    const auto appendElapsed = Clock::now() - appendStart;

    std::uint64_t replayed = 0;
    std::uint64_t replayLastSequence = 0;
    const auto recoveryStart = Clock::now();
    std::uint64_t journalBytes = 0;
    {
        EventJournal recovered(path);
        const auto recoveryElapsed = Clock::now() - recoveryStart;
        const auto replayStart = Clock::now();
        std::string error;
        const auto replayOk = recovered.Replay([&](const JournalRecord& record) {
            ++replayed;
            replayLastSequence = record.sequence;
            return true;
        }, error);
        const auto replayElapsed = Clock::now() - replayStart;
        journalBytes = recovered.StorageMetrics().fileBytes;
        std::sort(appendLatency.begin(), appendLatency.end());
        const auto percentile = [&](double p) {
            return appendLatency[static_cast<std::size_t>(
                p * static_cast<double>(appendLatency.size() - 1))];
        };
        const auto seconds = std::chrono::duration<double>(appendElapsed).count();
        std::cout << "scenario=durable_journal_append_recovery"
                  << " records=" << count
                  << " payload_bytes=" << payload.size()
                  << " append_records_s=" << (seconds > 0
                      ? static_cast<std::uint64_t>(count / seconds) : 0)
                  << " append_p50_ns=" << percentile(.50)
                  << " append_p95_ns=" << percentile(.95)
                  << " append_p99_ns=" << percentile(.99)
                  << " recovery_ms=" << std::chrono::duration<double, std::milli>(recoveryElapsed).count()
                  << " replay_ms=" << std::chrono::duration<double, std::milli>(replayElapsed).count()
                  << " journal_bytes=" << journalBytes
                  << " replayed=" << replayed
                  << " last_sequence=" << replayLastSequence << '\n';
        const auto processAfter = Benchmarks::CaptureProcessMetrics();
        const auto totalSeconds = std::chrono::duration<double>(Clock::now() - appendStart).count();
        Benchmarks::PrintProcessMetricDelta(processBefore, processAfter, totalSeconds);
        std::cout << '\n';
        if (!replayOk) std::cerr << "journal replay failed: " << error << '\n';
        if (!replayOk || replayed != count || replayLastSequence != lastSequence) {
            std::filesystem::remove(path);
            return 4;
        }
    }
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    return 0;
}
