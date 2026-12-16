#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#pragma comment(lib, "psapi.lib")
#endif

namespace GPlatform::Runtime
{
    enum class DiagnosticSeverity : std::uint8_t { Info, Warning, Error };

    struct RuntimeResourceSample
    {
        double processCpuPercent = 0.0;
        std::uint64_t residentBytes = 0;
        std::uint64_t privateBytes = 0;
        bool cpuAvailable = false;
        bool memoryAvailable = false;
        bool gpuAvailable = false; // No fabricated GPU values; renderer-specific providers may add them later.
    };

    struct RuntimePhaseSample
    {
        std::string phase;
        double lastMilliseconds = 0.0;
        double averageMilliseconds = 0.0;
        double maximumMilliseconds = 0.0;
        std::uint64_t sampleCount = 0;
    };

    struct RuntimeDiagnosticAlert
    {
        DiagnosticSeverity severity = DiagnosticSeverity::Info;
        std::string source;
        std::string message;
        std::uint64_t frameIndex = 0;
    };

    struct RuntimeSystemStatus
    {
        std::string system;
        bool healthy = true;
        std::string detail;
        std::uint64_t lastFrameIndex = 0;
    };

    struct RuntimeTelemetrySnapshot
    {
        std::uint64_t frameCount = 0;
        double lastFrameMilliseconds = 0.0;
        double averageFrameMilliseconds = 0.0;
        double framesPerSecond = 0.0;
        double p95FrameMilliseconds = 0.0;
        RuntimeResourceSample resources{};
        std::vector<RuntimePhaseSample> phases;
        std::vector<RuntimeSystemStatus> systems;
        std::vector<RuntimeDiagnosticAlert> alerts;
    };

    // Thread-safe, bounded runtime telemetry. Samples are recorded by the live
    // frame pipeline; resource values are queried from the current process.
    class RuntimeDiagnostics final
    {
    public:
        explicit RuntimeDiagnostics(std::size_t historyCapacity = 240)
            : m_capacity((std::max)(std::size_t{1}, historyCapacity)) {}

        void RecordPhase(const char* name, double milliseconds)
        {
            if (!name || !std::isfinite(milliseconds) || milliseconds < 0.0) return;
            std::scoped_lock lock(m_mutex);
            auto& item = FindOrCreatePhase(name);
            item.lastMilliseconds = milliseconds;
            item.maximumMilliseconds = (std::max)(item.maximumMilliseconds, milliseconds);
            ++item.sampleCount;
            const double previousTotal = item.averageMilliseconds * static_cast<double>(item.sampleCount - 1);
            item.averageMilliseconds = (previousTotal + milliseconds) / static_cast<double>(item.sampleCount);
        }

        void RecordFrame(double milliseconds, std::uint64_t frameIndex)
        {
            if (!std::isfinite(milliseconds) || milliseconds < 0.0) return;
            std::scoped_lock lock(m_mutex);
            m_frameHistory.push_back(milliseconds);
            while (m_frameHistory.size() > m_capacity) m_frameHistory.pop_front();
            ++m_totalFrames;
            m_lastFrameMilliseconds = milliseconds;
            if (milliseconds > 0.0) m_lastFps = 1000.0 / milliseconds;
            if (milliseconds >= m_frameWarningMilliseconds)
                AddAlertLocked({DiagnosticSeverity::Warning, "FrameExecution",
                    "Frame execution exceeded the configured time budget.", frameIndex});
        }

        void SetFrameWarningThreshold(double milliseconds) noexcept
        {
            if (!std::isfinite(milliseconds) || milliseconds <= 0.0) return;
            std::scoped_lock lock(m_mutex);
            m_frameWarningMilliseconds = milliseconds;
        }

        void RecordSystemHealth(std::string system, bool healthy, std::string detail,
            std::uint64_t frameIndex)
        {
            std::scoped_lock lock(m_mutex);
            const auto found = std::find_if(m_systems.begin(), m_systems.end(),
                [&](const RuntimeSystemStatus& item) { return item.system == system; });
            if (found == m_systems.end())
                m_systems.push_back(RuntimeSystemStatus{system, healthy, detail, frameIndex});
            else
            {
                found->healthy = healthy;
                found->detail = detail;
                found->lastFrameIndex = frameIndex;
            }
            if (!healthy)
                AddAlertLocked({DiagnosticSeverity::Error, std::move(system),
                    detail.empty() ? "Runtime system reported an unhealthy state." : std::move(detail), frameIndex});
        }

        [[nodiscard]] RuntimeTelemetrySnapshot Snapshot() const
        {
            std::scoped_lock lock(m_mutex);
            RuntimeTelemetrySnapshot result;
            result.frameCount = m_totalFrames;
            result.lastFrameMilliseconds = m_lastFrameMilliseconds;
            result.framesPerSecond = m_lastFps;
            result.phases = m_phases;
            result.systems = m_systems;
            result.alerts.assign(m_alerts.begin(), m_alerts.end());
            result.resources = SampleResourcesLocked();
            if (!m_frameHistory.empty())
            {
                double total = 0.0;
                std::vector<double> ordered(m_frameHistory.begin(), m_frameHistory.end());
                for (const double value : ordered) total += value;
                result.averageFrameMilliseconds = total / static_cast<double>(ordered.size());
                std::sort(ordered.begin(), ordered.end());
                const auto index = static_cast<std::size_t>(std::ceil(0.95 * static_cast<double>(ordered.size()))) - 1;
                result.p95FrameMilliseconds = ordered[(std::min)(index, ordered.size() - 1)];
            }
            return result;
        }

        void Clear() noexcept
        {
            std::scoped_lock lock(m_mutex);
            m_frameHistory.clear();
            m_phases.clear();
            m_systems.clear();
            m_alerts.clear();
            m_totalFrames = 0;
            m_lastFrameMilliseconds = 0.0;
            m_lastFps = 0.0;
            m_lastCpuClock = std::clock();
            m_lastWallClock = std::chrono::steady_clock::now();
        }

    private:
        RuntimePhaseSample& FindOrCreatePhase(const std::string& name)
        {
            const auto found = std::find_if(m_phases.begin(), m_phases.end(),
                [&](const RuntimePhaseSample& item) { return item.phase == name; });
            if (found != m_phases.end()) return *found;
            m_phases.push_back(RuntimePhaseSample{});
            m_phases.back().phase = name;
            return m_phases.back();
        }

        void AddAlertLocked(RuntimeDiagnosticAlert alert)
        {
            m_alerts.push_back(std::move(alert));
            while (m_alerts.size() > 128) m_alerts.pop_front();
        }

        RuntimeResourceSample SampleResourcesLocked() const
        {
            RuntimeResourceSample sample;
#if defined(_WIN32)
            const auto now = std::chrono::steady_clock::now();
            const std::clock_t cpuNow = std::clock();
            const double wallSeconds = std::chrono::duration<double>(now - m_lastWallClock).count();
            const double cpuSeconds = static_cast<double>(cpuNow - m_lastCpuClock) /
                static_cast<double>(CLOCKS_PER_SEC);
            if (wallSeconds > 0.0 && cpuSeconds >= 0.0)
            {
                sample.processCpuPercent = (std::max)(0.0, cpuSeconds / wallSeconds * 100.0);
                sample.cpuAvailable = true;
            }
            m_lastWallClock = now;
            m_lastCpuClock = cpuNow;
            PROCESS_MEMORY_COUNTERS_EX memory{};
            memory.cb = sizeof(memory);
            if (GetProcessMemoryInfo(GetCurrentProcess(),
                reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)))
            {
                sample.residentBytes = static_cast<std::uint64_t>(memory.WorkingSetSize);
                sample.privateBytes = static_cast<std::uint64_t>(memory.PrivateUsage);
                sample.memoryAvailable = true;
            }
#endif
            return sample;
        }

        const std::size_t m_capacity;
        mutable std::mutex m_mutex;
        mutable std::chrono::steady_clock::time_point m_lastWallClock = std::chrono::steady_clock::now();
        mutable std::clock_t m_lastCpuClock = std::clock();
        std::deque<double> m_frameHistory;
        std::vector<RuntimePhaseSample> m_phases;
        std::vector<RuntimeSystemStatus> m_systems;
        std::deque<RuntimeDiagnosticAlert> m_alerts;
        std::uint64_t m_totalFrames = 0;
        double m_lastFrameMilliseconds = 0.0;
        double m_lastFps = 0.0;
        double m_frameWarningMilliseconds = 33.333333;
    };
}
