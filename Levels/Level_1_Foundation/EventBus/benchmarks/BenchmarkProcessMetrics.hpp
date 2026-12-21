#pragma once

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#endif

namespace GPlatform::Events::Benchmarks {
struct ProcessMetrics {
    double cpuSeconds = 0.0;
    std::uint64_t rssBytes = 0;
    std::uint64_t readBytes = 0;
    std::uint64_t writeBytes = 0;
};

inline std::uint64_t ReadMetric(const std::string& line, const std::string& key) {
    const auto pos = line.find(key);
    if (pos == std::string::npos) return 0;
    std::istringstream input(line.substr(pos + key.size()));
    std::uint64_t value = 0;
    input >> value;
    return value;
}

inline ProcessMetrics CaptureProcessMetrics() {
    ProcessMetrics result;
#if defined(_WIN32)
    FILETIME created{}, exited{}, kernel{}, user{};
    if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) {
        ULARGE_INTEGER k{}, u{};
        k.LowPart = kernel.dwLowDateTime; k.HighPart = kernel.dwHighDateTime;
        u.LowPart = user.dwLowDateTime; u.HighPart = user.dwHighDateTime;
        result.cpuSeconds = static_cast<double>(k.QuadPart + u.QuadPart) / 10'000'000.0;
    }
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb = sizeof(memory);
    if (GetProcessMemoryInfo(GetCurrentProcess(),
            reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)))
        result.rssBytes = static_cast<std::uint64_t>(memory.WorkingSetSize);
    IO_COUNTERS io{};
    if (GetProcessIoCounters(GetCurrentProcess(), &io)) {
        result.readBytes = io.ReadTransferCount;
        result.writeBytes = io.WriteTransferCount;
    }
#else
    rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) == 0) {
        result.cpuSeconds = static_cast<double>(usage.ru_utime.tv_sec + usage.ru_stime.tv_sec)
            + static_cast<double>(usage.ru_utime.tv_usec + usage.ru_stime.tv_usec) / 1'000'000.0;
        result.rssBytes = static_cast<std::uint64_t>(usage.ru_maxrss) * 1024u;
    }
    std::ifstream status("/proc/self/status");
    std::string line;
    while (std::getline(status, line))
        if (line.rfind("VmRSS:", 0) == 0) result.rssBytes = ReadMetric(line, "VmRSS:") * 1024u;
    std::ifstream io("/proc/self/io");
    while (std::getline(io, line)) {
        if (line.rfind("read_bytes:", 0) == 0) result.readBytes = ReadMetric(line, "read_bytes:");
        if (line.rfind("write_bytes:", 0) == 0) result.writeBytes = ReadMetric(line, "write_bytes:");
    }
#endif
    return result;
}

inline void PrintProcessMetricDelta(const ProcessMetrics& before,
                                    const ProcessMetrics& after,
                                    double elapsedSeconds) {
    const auto mib = [](std::uint64_t value) {
        return static_cast<double>(value) / (1024.0 * 1024.0);
    };
    const auto delta = [](std::uint64_t end, std::uint64_t start) {
        return end > start ? end - start : 0;
    };
    const double cpu = std::max(0.0, after.cpuSeconds - before.cpuSeconds);
    std::cout << " process_cpu_percent=" << (elapsedSeconds > 0 ? cpu * 100.0 / elapsedSeconds : 0.0)
              << " rss_delta_mib=" << mib(delta(after.rssBytes, before.rssBytes))
              << " io_read_delta_mib=" << mib(delta(after.readBytes, before.readBytes))
              << " io_write_delta_mib=" << mib(delta(after.writeBytes, before.writeBytes));
}
} // namespace GPlatform::Events::Benchmarks
