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
        using FaultObserver = std::function<void(const RuntimeFaultRecord&)>;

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

        void SetFaultObserver(FaultObserver observer)
        {
            std::scoped_lock lock(m_mutex);
            m_faultObserver = std::move(observer);
        }

        [[nodiscard]] bool ReportFault(const std::string& subsystem,
            std::string message, RuntimeFaultSeverity severity = RuntimeFaultSeverity::Recoverable)
        {
            std::unique_lock lock(m_mutex);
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

            const RuntimeFaultRecord publishedRecord = m_history.back();
            const auto observer = m_faultObserver;
            lock.unlock();
            if (observer)
            {
                try { observer(publishedRecord); }
                catch (...) {}
            }
            return true;
        }

        // Stops the failed subsystem and all transitive dependents, then restarts
        // only that affected closure in dependency order. Failed restart leaves
        // the entire closure isolated and activates safe mode.
        [[nodiscard]] bool Recover(const std::string& failedSubsystem,
            std::size_t maximumAttempts = 2)
        {
            std::vector<std::size_t> order;
            std::vector<Action> stops;
            std::vector<Action> restarts;
            std::size_t faultSequence = 0;
            {
                std::unique_lock lock(m_mutex);
                if (m_recovering || maximumAttempts == 0) return false;
                const auto root = m_indices.find(failedSubsystem);
                if (root == m_indices.end() || !m_subsystems[root->second].faulted) return false;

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

                const auto affectedCount = static_cast<std::size_t>(
                    std::count(affected.begin(), affected.end(), true));
                std::vector<bool> visited(m_subsystems.size(), false);
                while (order.size() < affectedCount)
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
                            if (affected[dep->second] && !visited[dep->second])
                            { ready = false; break; }
                        }
                        if (ready) { visited[i] = true; order.push_back(i); progressed = true; }
                    }
                    if (!progressed) { m_safeMode = true; return false; }
                }

                const auto record = std::find_if(m_history.rbegin(), m_history.rend(),
                    [&](const RuntimeFaultRecord& item) { return item.subsystem == failedSubsystem && !item.recovered; });
                if (record == m_history.rend()) return false;
                faultSequence = record->sequence;

                stops.reserve(order.size());
                restarts.reserve(order.size());
                for (const auto index : order)
                {
                    stops.push_back(m_subsystems[index].stop);
                    restarts.push_back(m_subsystems[index].restart);
                }
                m_recovering = true;
            }

            RecoveryFlagGuard recoveryGuard{*this};

            const auto updateRecord = [&](const auto& update)
            {
                std::scoped_lock lock(m_mutex);
                const auto record = std::find_if(m_history.begin(), m_history.end(),
                    [&](const RuntimeFaultRecord& item) { return item.sequence == faultSequence; });
                if (record != m_history.end())
                {
                    update(*record);
                    Persist(*record);
                }
            };

            bool allStopped = true;
            for (std::size_t reverse = order.size(); reverse > 0; --reverse)
            {
                const auto position = reverse - 1;
                bool stopped = false;
                try { stopped = stops[position](); } catch (...) {}
                {
                    std::scoped_lock lock(m_mutex);
                    m_subsystems[order[position]].isolated = stopped;
                }
                if (!stopped) allStopped = false;
            }
            if (!allStopped)
            {
                updateRecord([](RuntimeFaultRecord& record) { record.isolated = true; });
                std::scoped_lock lock(m_mutex);
                m_safeMode = true;
                return false;
            }

            for (std::size_t attempt = 0; attempt < maximumAttempts; ++attempt)
            {
                updateRecord([](RuntimeFaultRecord& record) { ++record.recoveryAttempts; });
                bool restarted = true;
                for (std::size_t i = 0; i < order.size(); ++i)
                {
                    bool started = false;
                    try { started = restarts[i](); } catch (...) {}
                    if (!started) { restarted = false; break; }
                }
                if (restarted)
                {
                    {
                        std::scoped_lock lock(m_mutex);
                        for (const auto index : order)
                        {
                            m_subsystems[index].isolated = false;
                            m_subsystems[index].faulted = false;
                        }
                    }
                    updateRecord([](RuntimeFaultRecord& record)
                    {
                        record.recovered = true;
                        record.isolated = false;
                    });
                    return true;
                }

                bool rollbackSucceeded = true;
                for (std::size_t reverse = order.size(); reverse > 0; --reverse)
                {
                    const auto position = reverse - 1;
                    bool stopped = false;
                    try { stopped = stops[position](); } catch (...) {}
                    {
                        std::scoped_lock lock(m_mutex);
                        m_subsystems[order[position]].isolated = stopped;
                    }
                    if (!stopped) rollbackSucceeded = false;
                }
                if (!rollbackSucceeded)
                {
                    std::scoped_lock lock(m_mutex);
                    m_safeMode = true;
                    break;
                }
            }

            updateRecord([](RuntimeFaultRecord& record) { record.isolated = true; });
            {
                std::scoped_lock lock(m_mutex);
                m_safeMode = true;
            }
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
        struct RecoveryFlagGuard
        {
            RuntimeFaultRecovery& owner;
            ~RecoveryFlagGuard()
            {
                std::scoped_lock lock(owner.m_mutex);
                owner.m_recovering = false;
            }
        };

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
        FaultObserver m_faultObserver;
        std::size_t m_sequence = 0;
        bool m_recovering = false;
        bool m_safeMode = false;
    };
}
