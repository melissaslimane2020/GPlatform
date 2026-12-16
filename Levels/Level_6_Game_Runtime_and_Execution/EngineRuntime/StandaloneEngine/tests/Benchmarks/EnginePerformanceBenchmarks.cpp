#include "Engine/Events/EventBus.hpp"
#include "Engine/Memory/MemoryManager.hpp"
#include "Engine/Platform/PlatformInfo.hpp"
#include "Engine/Threading/ThreadPool.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include <cstdint>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <numeric>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#elif defined(__linux__) || defined(__APPLE__)
#include <sys/resource.h>
#endif

namespace {
using Clock = std::chrono::steady_clock;

struct Options {
    std::size_t tasks{100000};
    std::size_t events{100000};
    std::size_t resources{100000};
    std::size_t repeat{5};
    std::size_t warmup{1};
    std::vector<std::size_t> threads;
    std::string output;
};

struct Sample {
    std::size_t workers{};
    double wall_ms{};
    double task_wall_ms{};
    double event_wall_ms{};
    double allocation_wall_ms{};
    double cpu_ms{};
    double cpu_percent{};
    std::uint64_t peak_rss_bytes{};
    std::uint64_t task_throughput{};
    std::uint64_t event_throughput{};
    std::uint64_t allocation_throughput{};
    std::uint64_t task_p50_ns{};
    std::uint64_t task_p95_ns{};
    std::uint64_t task_p99_ns{};
    std::uint64_t event_p50_ns{};
    std::uint64_t event_p95_ns{};
    std::uint64_t event_p99_ns{};
    std::uint64_t tasks{};
    std::uint64_t events{};
    std::uint64_t resources{};
    std::uint64_t callbacks{};
    std::uint64_t callback_checksum{};
    std::uint64_t allocated_bytes{};
};

std::uint64_t peak_rss_bytes() {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof(counters);
    if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
        return static_cast<std::uint64_t>(counters.PeakWorkingSetSize);
    return 0;
#elif defined(__APPLE__)
    rusage usage{};
    return getrusage(RUSAGE_SELF, &usage) == 0 ? static_cast<std::uint64_t>(usage.ru_maxrss) : 0;
#elif defined(__linux__)
    rusage usage{};
    return getrusage(RUSAGE_SELF, &usage) == 0 ? static_cast<std::uint64_t>(usage.ru_maxrss) * 1024u : 0;
#else
    return 0;
#endif
}


std::string cpu_model() {
#if defined(_WIN32)
    if (const char* value = std::getenv("PROCESSOR_IDENTIFIER")) return value;
#elif defined(__linux__)
    std::ifstream cpuinfo("/proc/cpuinfo");
    std::string line;
    while (std::getline(cpuinfo, line)) {
        if (line.rfind("model name", 0) == 0 || line.rfind("Hardware", 0) == 0) {
            const auto colon = line.find(':');
            if (colon != std::string::npos) return line.substr(colon + 1);
        }
    }
#endif
    return "unavailable";
}

const char* architecture_name() {
#if defined(__x86_64__) || defined(_M_X64)
    return "x86_64";
#elif defined(__i386__) || defined(_M_IX86)
    return "x86";
#elif defined(__aarch64__) || defined(_M_ARM64)
    return "arm64";
#elif defined(__arm__) || defined(_M_ARM)
    return "arm";
#else
    return "unknown";
#endif
}

std::uint64_t percentile(std::vector<std::uint64_t>& values, double fraction) {
    if (values.empty()) return 0;
    const auto index = static_cast<std::size_t>(std::ceil(fraction * static_cast<double>(values.size()))) - 1;
    std::nth_element(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(index), values.end());
    return values[index];
}

std::vector<std::size_t> parse_threads(const std::string& text) {
    std::vector<std::size_t> result;
    std::stringstream input(text);
    std::string part;
    while (std::getline(input, part, ',')) {
        if (part.empty()) continue;
        const auto value = static_cast<std::size_t>(std::stoull(part));
        if (value == 0 || value > 4096) throw std::invalid_argument("thread counts must be in [1, 4096]");
        result.push_back(value);
    }
    if (result.empty()) throw std::invalid_argument("--threads requires at least one count");
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

Options parse_args(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) throw std::invalid_argument("missing value for " + arg);
            return argv[++i];
        };
        if (arg == "--tasks") options.tasks = std::stoull(value());
        else if (arg == "--events") options.events = std::stoull(value());
        else if (arg == "--resources") options.resources = std::stoull(value());
        else if (arg == "--repeat") options.repeat = std::stoull(value());
        else if (arg == "--warmup") options.warmup = std::stoull(value());
        else if (arg == "--threads") options.threads = parse_threads(value());
        else if (arg == "--output") options.output = value();
        else if (arg == "--help") {
            std::cout << "engine_performance_benchmarks [--tasks N] [--events N] [--resources N] "
                         "[--threads 1,2,4] [--repeat N] [--warmup N] [--output report.json]\n";
            std::exit(0);
        } else throw std::invalid_argument("unknown argument: " + arg);
    }
    if (options.tasks == 0 || options.events == 0 || options.resources == 0 || options.repeat == 0)
        throw std::invalid_argument("workload sizes and repeat count must be greater than zero");
    if (options.resources > std::numeric_limits<std::size_t>::max() / 128u)
        throw std::invalid_argument("resource count is too large for safe memory quota sizing");
    if (options.threads.empty()) {
        const auto hardware = std::max(1u, std::thread::hardware_concurrency());
        options.threads = {1, 2, 4, static_cast<std::size_t>(hardware)};
        std::sort(options.threads.begin(), options.threads.end());
        options.threads.erase(std::unique(options.threads.begin(), options.threads.end()), options.threads.end());
    }
    return options;
}

Sample run_sample(const Options& options, std::size_t workers) {
    Sample sample;
    sample.workers = workers;
    sample.tasks = options.tasks;
    sample.events = options.events;
    sample.resources = options.resources;
    std::atomic<std::uint64_t> checksum{0};
    std::atomic<std::uint64_t> callback_count{0};
    std::vector<std::uint64_t> task_latency(options.tasks);
    std::vector<std::uint64_t> event_latency(options.events);

    const auto cpu_start = std::clock();
    const auto wall_start = Clock::now();
    const auto task_start = Clock::now();

    {
        Engine::ThreadPool pool(workers);
        std::vector<std::future<void>> futures;
        futures.reserve(options.tasks);
        for (std::size_t i = 0; i < options.tasks; ++i) {
            const auto submitted = Clock::now();
            futures.emplace_back(pool.submit([&, i, submitted] {
                checksum.fetch_add((i * 2654435761ull) ^ 0x9e3779b97f4a7c15ull, std::memory_order_relaxed);
                task_latency[i] = static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - submitted).count());
            }));
        }
        for (auto& future : futures) future.get();
        const auto stats = pool.stats();
        if (stats.completed < options.tasks) throw std::runtime_error("ThreadPool completed fewer tasks than submitted");
    }
    const auto task_end = Clock::now();

    Engine::EventBus bus;
    const auto event_start = Clock::now();
    std::atomic<std::uint64_t> callbacks{0};
    bus.subscribe<std::uint64_t>([&](const std::uint64_t& value) {
        callback_count.fetch_add(1, std::memory_order_relaxed);
        callbacks.fetch_add(value ^ 0x5a5a5a5aull, std::memory_order_relaxed);
    });
    std::vector<std::thread> event_workers;
    event_workers.reserve(workers);
    for (std::size_t worker = 0; worker < workers; ++worker) {
        const auto begin = options.events * worker / workers;
        const auto end = options.events * (worker + 1) / workers;
        event_workers.emplace_back([&, begin, end] {
            for (std::size_t i = begin; i < end; ++i) {
                const auto start = Clock::now();
                bus.publish(static_cast<std::uint64_t>(i));
                event_latency[i] = static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count());
            }
        });
    }
    for (auto& worker : event_workers) worker.join();
    const auto event_end = Clock::now();

    const auto allocation_start = Clock::now();
    Engine::MemoryManager memory(std::max<std::size_t>(256u * 1024u * 1024u, options.resources * 128u));
    std::vector<void*> allocations(options.resources, nullptr);
    std::vector<std::thread> allocation_workers;
    allocation_workers.reserve(workers);
    for (std::size_t worker = 0; worker < workers; ++worker) {
        const auto begin = options.resources * worker / workers;
        const auto end = options.resources * (worker + 1) / workers;
        allocation_workers.emplace_back([&, begin, end] {
            for (std::size_t i = begin; i < end; ++i) allocations[i] = memory.allocate(64);
        });
    }
    for (auto& worker : allocation_workers) worker.join();
    for (auto* block : allocations) {
        if (!block) throw std::runtime_error("MemoryManager allocation failed during benchmark");
    }
    sample.allocated_bytes = static_cast<std::uint64_t>(memory.live_bytes());
    if (sample.allocated_bytes != static_cast<std::uint64_t>(options.resources) * 64u)
        throw std::runtime_error("MemoryManager live-byte accounting mismatch");
    allocation_workers.clear();
    for (std::size_t worker = 0; worker < workers; ++worker) {
        const auto begin = options.resources * worker / workers;
        const auto end = options.resources * (worker + 1) / workers;
        allocation_workers.emplace_back([&, begin, end] {
            for (std::size_t i = begin; i < end; ++i) memory.deallocate(allocations[i]);
        });
    }
    for (auto& worker : allocation_workers) worker.join();
    if (memory.live_allocations() != 0 || memory.live_bytes() != 0)
        throw std::runtime_error("MemoryManager did not release all benchmark allocations");
    const auto allocation_end = Clock::now();

    const auto wall_end = Clock::now();
    const auto cpu_end = std::clock();
    const double wall_seconds = std::chrono::duration<double>(wall_end - wall_start).count();
    const double cpu_seconds = static_cast<double>(cpu_end - cpu_start) / CLOCKS_PER_SEC;
    sample.wall_ms = wall_seconds * 1000.0;
    sample.task_wall_ms = std::chrono::duration<double, std::milli>(task_end - task_start).count();
    sample.event_wall_ms = std::chrono::duration<double, std::milli>(event_end - event_start).count();
    sample.allocation_wall_ms = std::chrono::duration<double, std::milli>(allocation_end - allocation_start).count();
    sample.cpu_ms = cpu_seconds * 1000.0;
    sample.cpu_percent = wall_seconds > 0.0 ? (cpu_seconds / wall_seconds) * 100.0 : 0.0;
    sample.peak_rss_bytes = peak_rss_bytes();
    sample.task_throughput = static_cast<std::uint64_t>(static_cast<double>(options.tasks) / std::chrono::duration<double>(task_end - task_start).count());
    sample.event_throughput = static_cast<std::uint64_t>(static_cast<double>(options.events) / std::chrono::duration<double>(event_end - event_start).count());
    sample.allocation_throughput = static_cast<std::uint64_t>(static_cast<double>(options.resources) / std::chrono::duration<double>(allocation_end - allocation_start).count());
    sample.task_p50_ns = percentile(task_latency, 0.50);
    sample.task_p95_ns = percentile(task_latency, 0.95);
    sample.task_p99_ns = percentile(task_latency, 0.99);
    sample.event_p50_ns = percentile(event_latency, 0.50);
    sample.event_p95_ns = percentile(event_latency, 0.95);
    sample.event_p99_ns = percentile(event_latency, 0.99);
    sample.callbacks = callback_count.load(std::memory_order_relaxed);
    sample.callback_checksum = callbacks.load(std::memory_order_relaxed);
    if (sample.callbacks != options.events) throw std::runtime_error("EventBus callback count mismatch");
    return sample;
}

void write_sample(std::ostream& out, const Sample& s) {
    out << "    {\"workers\":" << s.workers
        << ",\"wall_ms\":" << s.wall_ms
        << ",\"task_wall_ms\":" << s.task_wall_ms
        << ",\"event_wall_ms\":" << s.event_wall_ms
        << ",\"allocation_wall_ms\":" << s.allocation_wall_ms
        << ",\"cpu_ms\":" << s.cpu_ms
        << ",\"cpu_percent_one_core_equivalent\":" << s.cpu_percent
        << ",\"peak_rss_bytes\":" << s.peak_rss_bytes
        << ",\"tasks\":" << s.tasks
        << ",\"task_throughput_per_second\":" << s.task_throughput
        << ",\"task_latency_ns\":{\"p50\":" << s.task_p50_ns << ",\"p95\":" << s.task_p95_ns << ",\"p99\":" << s.task_p99_ns << "}"
        << ",\"events\":" << s.events
        << ",\"event_throughput_per_second\":" << s.event_throughput
        << ",\"event_latency_ns\":{\"p50\":" << s.event_p50_ns << ",\"p95\":" << s.event_p95_ns << ",\"p99\":" << s.event_p99_ns << "}"
        << ",\"callback_count\":" << s.callbacks
        << ",\"callbacks_checksum\":" << s.callback_checksum
        << ",\"resources\":" << s.resources
        << ",\"allocated_bytes_peak_live\":" << s.allocated_bytes
        << ",\"allocation_operations_per_second\":" << s.allocation_throughput << "}";
}
}

int main(int argc, char** argv) {
    try {
        const auto options = parse_args(argc, argv);
        std::ofstream file;
        std::ostream* out = &std::cout;
        if (!options.output.empty()) {
            file.open(options.output, std::ios::out | std::ios::trunc);
            if (!file) throw std::runtime_error("cannot open output report: " + options.output);
            out = &file;
        }
        *out << std::fixed << std::setprecision(3);
        *out << "{\n  \"schema\":\"gplatform.engine.performance.v1\",\n"
             << "  \"host\":{\"os\":\"" << Engine::PlatformInfo::name()
             << "\",\"architecture\":\"" << architecture_name()
             << "\",\"cpu_model\":\"" << cpu_model()
             << "\",\"hardware_threads\":" << Engine::PlatformInfo::hardware_threads()
             << ",\"compiler\":\"" <<
#if defined(_MSC_VER)
             "MSVC " << _MSC_VER
#elif defined(__clang__)
             "Clang " << __clang_major__ << "." << __clang_minor__
#elif defined(__GNUC__)
             "GCC " << __GNUC__ << "." << __GNUC_MINOR__
#else
             "unknown"
#endif
             << "\"},\n  \"workload\":{\"tasks\":" << options.tasks
             << ",\"events\":" << options.events << ",\"resources\":" << options.resources
             << ",\"resource_allocation_bytes\":64},\n  \"repeat_count\":" << options.repeat
             << ",\n  \"warmup_count\":" << options.warmup << ",\n  \"samples\":[\n";
        bool first = true;
        for (const auto workers : options.threads) {
            for (std::size_t w = 0; w < options.warmup; ++w) (void)run_sample(options, workers);
            for (std::size_t repeat = 0; repeat < options.repeat; ++repeat) {
                if (!first) *out << ",\n";
                first = false;
                write_sample(*out, run_sample(options, workers));
            }
        }
        *out << "\n  ]\n}\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "benchmark error: " << error.what() << '\n';
        return 2;
    }
}
