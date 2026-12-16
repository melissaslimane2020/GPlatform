#pragma once

#include "GPlatform/Scene/SceneCommandProcessor.hpp"

#include <algorithm>
#include <cstddef>
#include <queue>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    // Command graph edges point from prerequisite -> dependent. A stable
    // topological sort keeps source order whenever two commands are otherwise
    // independent, while enforcing entity-lifecycle and read/write hazards.
    class CommandDependencyGraph final
    {
    public:
        struct Node
        {
            std::size_t commandIndex = 0;
            std::vector<std::size_t> dependents;
            std::size_t indegree = 0;
        };

        [[nodiscard]] bool AddCommand(std::size_t commandIndex)
        {
            if (m_indexByCommand.contains(commandIndex)) return false;
            m_indexByCommand.emplace(commandIndex, m_nodes.size());
            m_nodes.push_back(Node{commandIndex});
            return true;
        }

        [[nodiscard]] bool AddDependency(std::size_t prerequisite, std::size_t dependent)
        {
            const auto from = m_indexByCommand.find(prerequisite);
            const auto to = m_indexByCommand.find(dependent);
            if (from == m_indexByCommand.end() || to == m_indexByCommand.end() ||
                from->second == to->second) return false;
            auto& edges = m_nodes[from->second].dependents;
            if (std::find(edges.begin(), edges.end(), to->second) != edges.end()) return true;
            edges.push_back(to->second);
            ++m_nodes[to->second].indegree;
            return true;
        }

        [[nodiscard]] bool BuildExecutionOrder(std::vector<std::size_t>& order,
            std::string* error = nullptr) const
        {
            order.clear();
            std::vector<std::size_t> indegrees;
            indegrees.reserve(m_nodes.size());
            for (const auto& node : m_nodes) indegrees.push_back(node.indegree);
            // A min-heap makes ties deterministic by original command index.
            std::priority_queue<std::size_t, std::vector<std::size_t>, std::greater<>> ready;
            for (std::size_t i = 0; i < m_nodes.size(); ++i)
                if (indegrees[i] == 0) ready.push(i);
            while (!ready.empty())
            {
                const auto current = ready.top();
                ready.pop();
                order.push_back(m_nodes[current].commandIndex);
                for (const auto dependent : m_nodes[current].dependents)
                    if (--indegrees[dependent] == 0) ready.push(dependent);
            }
            if (order.size() != m_nodes.size())
            {
                order.clear();
                if (error) *error = "Command dependency cycle detected; batch cannot execute.";
                return false;
            }
            if (error) error->clear();
            return true;
        }

        [[nodiscard]] std::size_t CommandCount() const noexcept { return m_nodes.size(); }

        [[nodiscard]] static CommandDependencyGraph FromCommands(
            const std::vector<SceneCommand>& commands)
        {
            CommandDependencyGraph graph;
            for (std::size_t i = 0; i < commands.size(); ++i) (void)graph.AddCommand(i);

            std::size_t lastCreate = InvalidIndex;
            std::size_t lastRename = InvalidIndex;
            std::size_t lastTransform = InvalidIndex;
            std::size_t lastPosition = InvalidIndex;
            std::size_t lastRotation = InvalidIndex;
            std::size_t lastScale = InvalidIndex;

            for (std::size_t i = 0; i < commands.size(); ++i)
            {
                const auto kind = commands[i].kind;
                if (lastCreate != InvalidIndex) (void)graph.AddDependency(lastCreate, i);
                if (kind == SceneCommandKind::CreateEntity)
                {
                    if (i > 0) (void)graph.AddDependency(i - 1, i);
                    lastCreate = i;
                    lastRename = lastTransform = lastPosition = lastRotation = lastScale = InvalidIndex;
                    continue;
                }
                if (kind == SceneCommandKind::RenameEntity)
                {
                    if (lastRename != InvalidIndex) (void)graph.AddDependency(lastRename, i);
                    lastRename = i;
                    continue;
                }

                if (kind == SceneCommandKind::ResetTransform)
                {
                    if (lastTransform != InvalidIndex) (void)graph.AddDependency(lastTransform, i);
                    lastTransform = lastPosition = lastRotation = lastScale = i;
                    continue;
                }

                if (kind == SceneCommandKind::SetPosition || kind == SceneCommandKind::Translate)
                {
                    if (lastPosition != InvalidIndex) (void)graph.AddDependency(lastPosition, i);
                    lastPosition = i;
                }
                else if (kind == SceneCommandKind::SetRotation)
                {
                    if (lastRotation != InvalidIndex) (void)graph.AddDependency(lastRotation, i);
                    lastRotation = i;
                }
                else if (kind == SceneCommandKind::SetScale)
                {
                    if (lastScale != InvalidIndex) (void)graph.AddDependency(lastScale, i);
                    lastScale = i;
                }
                lastTransform = i;
            }
            return graph;
        }

    private:
        static constexpr std::size_t InvalidIndex = static_cast<std::size_t>(-1);
        std::vector<Node> m_nodes;
        std::unordered_map<std::size_t, std::size_t> m_indexByCommand;
    };
}
