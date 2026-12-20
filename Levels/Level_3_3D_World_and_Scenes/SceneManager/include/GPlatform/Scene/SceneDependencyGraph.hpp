#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    // Directed scene dependency graph. An edge A -> B means scene A requires B.
    // The graph stores metadata only; SceneManager/streaming code executes the
    // returned plans so loading and unloading remain under the owning runtime.
    class SceneDependencyGraph final
    {
    public:
        [[nodiscard]] bool RegisterScene(std::string sceneId, std::string* error = nullptr)
        {
            if (sceneId.empty()) return Fail(error, "Scene ID cannot be empty.");
            if (m_indices.contains(sceneId)) return Fail(error, "Scene is already registered: " + sceneId);
            m_indices.emplace(sceneId, m_sceneIds.size());
            m_sceneIds.push_back(std::move(sceneId));
            ClearError(error);
            return true;
        }

        [[nodiscard]] bool AddDependency(const std::string& sceneId,
            const std::string& dependencyId, std::string* error = nullptr)
        {
            const auto scene = m_indices.find(sceneId);
            const auto dependency = m_indices.find(dependencyId);
            if (scene == m_indices.end()) return Fail(error, "Unknown scene: " + sceneId);
            if (dependency == m_indices.end()) return Fail(error, "Unknown dependency scene: " + dependencyId);
            if (sceneId == dependencyId) return Fail(error, "A scene cannot depend on itself.");
            auto& dependencies = m_dependencies[sceneId];
            if (std::find(dependencies.begin(), dependencies.end(), dependencyId) != dependencies.end())
                return Fail(error, "Scene dependency already exists.");

            dependencies.push_back(dependencyId);
            std::vector<std::string> order;
            std::string validationError;
            if (!BuildLoadOrder(sceneId, order, &validationError))
            {
                dependencies.pop_back();
                if (dependencies.empty()) m_dependencies.erase(sceneId);
                return Fail(error, validationError);
            }
            ClearError(error);
            return true;
        }

        [[nodiscard]] bool RemoveDependency(const std::string& sceneId,
            const std::string& dependencyId, std::string* error = nullptr)
        {
            const auto scene = m_indices.find(sceneId);
            if (scene == m_indices.end()) return Fail(error, "Unknown scene: " + sceneId);
            auto found = m_dependencies.find(sceneId);
            if (found == m_dependencies.end()) return Fail(error, "Scene dependency was not found.");
            auto& dependencies = found->second;
            const auto item = std::find(dependencies.begin(), dependencies.end(), dependencyId);
            if (item == dependencies.end()) return Fail(error, "Scene dependency was not found.");
            dependencies.erase(item);
            if (dependencies.empty()) m_dependencies.erase(found);
            ClearError(error);
            return true;
        }

        // A scene cannot be removed while another registered scene depends on it.
        [[nodiscard]] bool UnregisterScene(const std::string& sceneId, std::string* error = nullptr)
        {
            const auto found = m_indices.find(sceneId);
            if (found == m_indices.end()) return Fail(error, "Unknown scene: " + sceneId);
            for (const auto& [dependent, dependencies] : m_dependencies)
                if (dependent != sceneId &&
                    std::find(dependencies.begin(), dependencies.end(), sceneId) != dependencies.end())
                    return Fail(error, "Cannot unregister scene '" + sceneId +
                        "' while dependent scene '" + dependent + "' still requires it.");

            m_dependencies.erase(sceneId);
            m_sceneIds.erase(m_sceneIds.begin() + static_cast<std::ptrdiff_t>(found->second));
            m_indices.clear();
            for (std::size_t i = 0; i < m_sceneIds.size(); ++i) m_indices.emplace(m_sceneIds[i], i);
            ClearError(error);
            return true;
        }

        [[nodiscard]] bool Contains(const std::string& sceneId) const noexcept
        {
            return m_indices.contains(sceneId);
        }

        [[nodiscard]] std::vector<std::string> DependenciesOf(const std::string& sceneId) const
        {
            const auto found = m_dependencies.find(sceneId);
            return found == m_dependencies.end() ? std::vector<std::string>{} : found->second;
        }

        [[nodiscard]] std::vector<std::string> DependentsOf(const std::string& sceneId) const
        {
            std::vector<std::string> result;
            if (!Contains(sceneId)) return result;
            for (const auto& candidate : m_sceneIds)
            {
                const auto found = m_dependencies.find(candidate);
                if (found != m_dependencies.end() &&
                    std::find(found->second.begin(), found->second.end(), sceneId) != found->second.end())
                    result.push_back(candidate);
            }
            return result;
        }

        // Dependencies appear before the requested scene. Transitive dependencies
        // are included exactly once, with deterministic registration-order traversal.
        [[nodiscard]] bool BuildLoadOrder(const std::string& sceneId,
            std::vector<std::string>& order, std::string* error = nullptr) const
        {
            order.clear();
            if (!Contains(sceneId)) return Fail(error, "Unknown scene: " + sceneId);
            std::unordered_map<std::string, unsigned char> marks;
            std::string cycle;
            const auto visit = [&](const auto& self, const std::string& current) -> bool
            {
                const auto mark = marks[current];
                if (mark == 2) return true;
                if (mark == 1) { cycle = current; return false; }
                marks[current] = 1;
                const auto found = m_dependencies.find(current);
                if (found != m_dependencies.end())
                {
                    for (const auto& dependency : found->second)
                    {
                        if (!Contains(dependency)) return false;
                        if (!self(self, dependency)) return false;
                    }
                }
                marks[current] = 2;
                order.push_back(current);
                return true;
            };
            if (!visit(visit, sceneId))
            {
                order.clear();
                return Fail(error, cycle.empty() ? "Scene graph contains an unknown dependency." :
                    "Scene dependency cycle detected at '" + cycle + "'.");
            }
            ClearError(error);
            return true;
        }

        // Unloading a required scene also requires unloading every transitive
        // dependent first; the returned order is the reverse of load order.
        [[nodiscard]] bool BuildUnloadOrder(const std::string& sceneId,
            std::vector<std::string>& order, std::string* error = nullptr) const
        {
            order.clear();
            if (!Contains(sceneId)) return Fail(error, "Unknown scene: " + sceneId);
            std::unordered_set<std::string> affected{sceneId};
            bool changed = true;
            while (changed)
            {
                changed = false;
                for (const auto& candidate : m_sceneIds)
                {
                    if (affected.contains(candidate)) continue;
                    const auto found = m_dependencies.find(candidate);
                    if (found == m_dependencies.end()) continue;
                    if (std::any_of(found->second.begin(), found->second.end(),
                        [&](const std::string& dependency) { return affected.contains(dependency); }))
                    {
                        affected.insert(candidate);
                        changed = true;
                    }
                }
            }

            // Build a deterministic topological order for the affected subgraph.
            std::vector<std::string> loadOrder;
            std::unordered_set<std::string> visited;
            const auto visit = [&](const auto& self, const std::string& current) -> bool
            {
                if (visited.contains(current)) return true;
                const auto found = m_dependencies.find(current);
                if (found != m_dependencies.end())
                    for (const auto& dependency : found->second)
                        if (affected.contains(dependency) && !self(self, dependency)) return false;
                visited.insert(current);
                loadOrder.push_back(current);
                return true;
            };
            for (const auto& candidate : m_sceneIds)
                if (affected.contains(candidate) && !visit(visit, candidate))
                    return Fail(error, "Scene dependency cycle prevents a safe unload order.");
            order.assign(loadOrder.rbegin(), loadOrder.rend());
            ClearError(error);
            return true;
        }

        [[nodiscard]] const std::vector<std::string>& RegisteredSceneIds() const noexcept { return m_sceneIds; }
        [[nodiscard]] std::size_t SceneCount() const noexcept { return m_sceneIds.size(); }
        [[nodiscard]] const std::string& LastError() const noexcept { return m_lastError; }

    private:
        bool Fail(std::string* output, std::string message) const
        {
            m_lastError = std::move(message);
            if (output) *output = m_lastError;
            return false;
        }
        void ClearError(std::string* output) const
        {
            m_lastError.clear();
            if (output) output->clear();
        }

        std::vector<std::string> m_sceneIds;
        std::unordered_map<std::string, std::size_t> m_indices;
        std::unordered_map<std::string, std::vector<std::string>> m_dependencies;
        mutable std::string m_lastError;
    };
}
