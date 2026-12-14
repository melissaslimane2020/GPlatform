#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <fstream>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace GPlatform::Core
{
    enum class RuntimeFaultSeverity { Recoverable, Serious, Critical };

    struct RuntimeFaultRecord
    {
        std::size_t sequence = 0;
        std::string subsystem;
        std::string message;
        RuntimeFaultSeverity severity = RuntimeFaultSeverity::Recoverable;
        std::chrono::system_clock::time_point timestamp{};
        std::size_t recoveryAttempts = 0;
        bool recovered = false;
        bool isolated = false;
    };

    // Owns fault isolation and dependency-aware restart policy. Callbacks must
    // stop/release and recreate the real subsystem; no synthetic success path exists.
    class RuntimeFaultRecovery final
    {
    public:
        using Action = std::function<bool()>;

        struct Subsystem
        {
            std::string name;
            std::vector<std::string> dependencies;
            Action stop;
            Action restart;
            bool faulted = false;
            bool isolated = false;
        };

        explicit RuntimeFaultRecovery(std::string historyFile = {})
            : m_historyFile(std::move(historyFile)) {}

        [[nodiscard]] bool RegisterSubsystem(std::string name,
            std::vector<std::string> dependencies, Action stop, Action restart)
        {
            std::scoped_lock lock(m_mutex);
            if (m_recovering || name.empty() || !stop || !restart || m_indices.contains(name))
                return false;
            std::unordered_set<std::string> unique;
            for (const auto& dependency : dependencies)
                if (dependency.empty() || dependency == name || !unique.insert(dependency).second)
                    return false;
            m_indices.emplace(name, m_subsystems.size());
            m_subsystems.push_back({std::move(name), std::move(dependencies),
                std::move(stop), std::move(restart), false});
            return true;
        }

        [[nodiscard]] bool ReportFault(const std::string& subsystem,
            std::string message, RuntimeFaultSeverity severity = RuntimeFaultSeverity::Recoverable)
        {
            std::scoped_lock lock(m_mutex);
            const auto found = m_indices.find(subsystem);
            if (found == m_indices.end() || message.empty()) return false;
            RuntimeFaultRecord record;
            record.sequence = ++m_sequence;
            record.subsystem = subsystem;
            record.message = std::move(message);
            record.severity = severity;
            record.timestamp = std::chrono::system_clock::now();
            m_subsystems[found->second].faulted = true;
            m_history.push_back(record);
            Persist(m_history.back());
            if (severity == RuntimeFaultSeverity::Critical)
                m_safeMode = true;
            return true;
        }

        // Stops the failed subsystem and all transitive dependents, then restarts
        // only that affected closure in dependency order. Failed restart leaves
        // the entire closure isolated and activates safe mode.
        [[nodiscard]] bool Recover(const std::string& failedSubsystem,
            std::size_t maximumAttempts = 2)
        {
            std::scoped_lock lock(m_mutex);
            if (m_recovering || maximumAttempts == 0) return false;
            const auto root = m_indices.find(failedSubsystem);
            if (root == m_indices.end()) return false;
            m_recovering = true;
            struct Guard { bool& value; ~Guard() { value = false; } } guard{m_recovering};

            std::vector<bool> affected(m_subsystems.size(), false);
            affected[root->second] = true;
            bool changed = true;
            while (changed)
            {
                changed = false;
                for (std::size_t i = 0; i < m_subsystems.size(); ++i)
                {
                    if (affected[i]) continue;
                    for (const auto& dependency : m_subsystems[i].dependencies)
                    {
                        const auto dep = m_indices.find(dependency);
                        if (dep == m_indices.end()) { m_safeMode = true; return false; }
                        if (affected[dep->second]) { affected[i] = true; changed = true; break; }
                    }
                }
            }

            std::vector<std::size_t> order;
            std::vector<bool> visited(m_subsystems.size(), false);
            while (order.size() < static_cast<std::size_t>(
                std::count(affected.begin(), affected.end(), true)))
            {
                bool progressed = false;
                for (std::size_t i = 0; i < m_subsystems.size(); ++i)
                {
                    if (!affected[i] || visited[i]) continue;
                    bool ready = true;
                    for (const auto& dependency : m_subsystems[i].dependencies)
                    {
                        const auto dep = m_indices.find(dependency);
                        if (dep == m_indices.end()) { m_safeMode = true; return false; }
                        if (affected[dep->second] && !visited[dep->second]) { ready = false; break; }
                    }
                    if (ready) { visited[i] = true; order.push_back(i); progressed = true; }
                }
                if (!progressed) { m_safeMode = true; return false; }
            }

            bool stopped = true;
            for (auto it = order.rbegin(); it != order.rend(); ++it)
            {
                try { if (!m_subsystems[*it].stop()) stopped = false; }
                catch (...) { stopped = false; }
                m_subsystems[*it].isolated = true;
            }
            if (!stopped) { m_safeMode = true; return false; }

            RuntimeFaultRecord* record = nullptr;
            for (auto it = m_history.rbegin(); it != m_history.rend(); ++it)
                if (it->subsystem == failedSubsystem) { record = &*it; break; }
            if (!record) return false;

            for (std::size_t attempt = 0; attempt < maximumAttempts; ++attempt)
            {
                ++record->recoveryAttempts;
                bool restarted = true;
                for (const auto index : order)
                {
                    try
                    {
                        if (!m_subsystems[index].restart()) { restarted = false; break; }
                    }
                    catch (...) { restarted = false; break; }
                }
                if (restarted)
                {
                    for (const auto index : order)
                    {
                        m_subsystems[index].isolated = false;
                        m_subsystems[index].faulted = false;
                    }
                    record->recovered = true;
                    record->isolated = false;
                    Persist(*record);
                    return true;
                }

                // Roll back partial restart before retrying; reverse dependency order.
                for (auto it = order.rbegin(); it != order.rend(); ++it)
                {
                    try { (void)m_subsystems[*it].stop(); } catch (...) {}
                    m_subsystems[*it].isolated = true;
                }
            }
            record->isolated = true;
            Persist(*record);
            m_safeMode = true;
            return false;
        }

        void Clear() noexcept
        {
            std::scoped_lock lock(m_mutex);
            if (m_recovering) return;
            m_subsystems.clear();
            m_indices.clear();
            m_history.clear();
            m_sequence = 0;
            m_safeMode = false;
        }

        [[nodiscard]] bool IsFaulted(const std::string& name) const
        {
            std::scoped_lock lock(m_mutex);
            const auto it = m_indices.find(name);
            return it != m_indices.end() && m_subsystems[it->second].faulted;
        }

        [[nodiscard]] bool IsIsolated(const std::string& name) const
        {
            std::scoped_lock lock(m_mutex);
            const auto it = m_indices.find(name);
            return it != m_indices.end() && m_subsystems[it->second].isolated;
        }
        [[nodiscard]] bool IsSafeMode() const noexcept
        {
            std::scoped_lock lock(m_mutex);
            return m_safeMode;
        }
        [[nodiscard]] std::vector<RuntimeFaultRecord> History() const
        {
            std::scoped_lock lock(m_mutex);
            return m_history;
        }

    private:
        void Persist(const RuntimeFaultRecord& record) noexcept
        {
            if (m_historyFile.empty()) return;
            try
            {
                const std::filesystem::path path(m_historyFile);
                if (!path.parent_path().empty())
                    std::filesystem::create_directories(path.parent_path());
                std::ofstream output(path, std::ios::app);
                if (!output) return;
                const auto time = std::chrono::duration_cast<std::chrono::milliseconds>(
                    record.timestamp.time_since_epoch()).count();
                output << record.sequence << '\t' << time << '\t' << record.subsystem
                    << '\t' << static_cast<int>(record.severity) << '\t'
                    << record.recoveryAttempts << '\t' << (record.recovered ? 1 : 0)
                    << '\t' << (record.isolated ? 1 : 0) << '\t' << record.message << '\n';
            }
            catch (...) {}
        }

        mutable std::mutex m_mutex;
        std::vector<Subsystem> m_subsystems;
        std::unordered_map<std::string, std::size_t> m_indices;
        std::vector<RuntimeFaultRecord> m_history;
        std::string m_historyFile;
        std::size_t m_sequence = 0;
        bool m_recovering = false;
        bool m_safeMode = false;
    };
}
