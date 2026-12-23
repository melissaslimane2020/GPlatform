#pragma once

#include "GPlatform/Scene/SceneCommandProcessor.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <queue>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    // Dependency edges always point prerequisite -> dependent. This component
    // models and plans work; it never executes commands or grants permission.
    class CommandDependencyGraph final
    {
    public:
        enum class DependencyKind : std::uint8_t
        {
            Ordering, Data, Resource, Lifecycle, ReadWrite,
            Completion, Conditional, Cleanup
        };

        enum class AccessMode : std::uint8_t
        {
            Read, Write, Create, Delete, Acquire, Release
        };

        enum class Severity : std::uint8_t { Info, Warning, Error };

        struct ResourceAccess
        {
            std::string resourceId;
            AccessMode mode = AccessMode::Read;
        };

        struct NodeDescriptor
        {
            std::string id;
            std::string commandType;
            std::string definitionRef;
            std::string definitionVersion;
            std::string targetId;
            std::string description;
            std::vector<ResourceAccess> resources;
            std::size_t sourceOrder = 0;
            bool effectsKnown = false;
            bool parallelSafe = false;
        };

        struct Edge
        {
            std::string prerequisite;
            std::string dependent;
            DependencyKind kind = DependencyKind::Ordering;
            // Conditional edges are metadata only. This planner deliberately
            // refuses to treat an unevaluated condition as satisfied.
            std::string condition;
            bool requiresSuccessfulCompletion = true;
        };

        struct Diagnostic
        {
            std::string code;
            std::string message;
            Severity severity = Severity::Error;
            std::string nodeId;
            std::string prerequisite;
            std::string dependent;
            std::vector<std::string> path;
        };

        struct Plan
        {
            std::uint64_t graphVersion = 0;
            std::uint64_t fingerprint = 0; // FNV-1a; identity checksum, not cryptographic.
            std::vector<std::string> orderedNodeIds;
            std::vector<std::vector<std::string>> independentWaves;
            bool executable = false;
        };

        struct Limits
        {
            std::size_t maxNodes = 100000;
            std::size_t maxEdges = 500000;
            std::size_t maxIdentifierBytes = 1024;
            std::size_t maxDescriptionBytes = 16384;
            std::size_t maxResourceAccessesPerNode = 4096;
        };

        CommandDependencyGraph() = default;
        explicit CommandDependencyGraph(Limits limits) : m_limits(limits) {}

        [[nodiscard]] bool AddNode(NodeDescriptor descriptor, Diagnostic* diagnostic = nullptr)
        {
            if (descriptor.id.empty() || descriptor.id.size() > m_limits.maxIdentifierBytes)
                return Fail(diagnostic, "CDG_NODE_ID_INVALID", "Node identifier is empty or exceeds the configured limit.");
            if (descriptor.commandType.empty())
                return Fail(diagnostic, "CDG_COMMAND_TYPE_MISSING", "A node must declare its typed command kind.");
            if (descriptor.commandType.size() > m_limits.maxIdentifierBytes ||
                descriptor.definitionRef.size() > m_limits.maxIdentifierBytes ||
                descriptor.definitionVersion.size() > m_limits.maxIdentifierBytes ||
                descriptor.targetId.size() > m_limits.maxIdentifierBytes)
                return Fail(diagnostic, "CDG_NODE_METADATA_TOO_LARGE", "Typed node metadata exceeds the configured identifier limit.");
            if (descriptor.resources.size() > m_limits.maxResourceAccessesPerNode)
                return Fail(diagnostic, "CDG_RESOURCE_ACCESS_LIMIT_EXCEEDED", "A node declares too many resource accesses.");
            if (descriptor.description.size() > m_limits.maxDescriptionBytes)
                return Fail(diagnostic, "CDG_DESCRIPTION_TOO_LARGE", "Node description exceeds the configured limit.");
            if (m_nodes.size() >= m_limits.maxNodes)
                return Fail(diagnostic, "CDG_NODE_LIMIT_EXCEEDED", "The graph node limit has been reached.");
            if (m_indexById.find(descriptor.id) != m_indexById.end())
                return Fail(diagnostic, "CDG_DUPLICATE_NODE_ID", "A node with this stable identifier already exists.");
            for (const auto& access : descriptor.resources)
            {
                if (access.resourceId.empty() || access.resourceId.size() > m_limits.maxIdentifierBytes)
                    return Fail(diagnostic, "CDG_RESOURCE_ID_INVALID", "Resource effects require a valid stable resource identifier.");
                if (!IsValidAccessMode(access.mode))
                    return Fail(diagnostic, "CDG_ACCESS_MODE_UNKNOWN", "The resource access mode is not supported.");
            }

            const std::size_t index = m_nodes.size();
            m_indexById.emplace(descriptor.id, index);
            m_nodes.push_back(std::move(descriptor));
            m_outgoing.emplace_back();
            m_incoming.emplace_back();
            ++m_version;
            ClearDiagnostic(diagnostic);
            return true;
        }

        [[nodiscard]] bool AddDependency(Edge edge, Diagnostic* diagnostic = nullptr)
        {
            if (edge.prerequisite.empty() || edge.dependent.empty())
                return Fail(diagnostic, "CDG_EDGE_ENDPOINT_EMPTY", "Both dependency endpoints must have stable identifiers.");
            if (edge.prerequisite == edge.dependent)
                return Fail(diagnostic, "CDG_SELF_DEPENDENCY", "A node cannot depend on itself.");
            const auto from = m_indexById.find(edge.prerequisite);
            const auto to = m_indexById.find(edge.dependent);
            if (from == m_indexById.end() || to == m_indexById.end())
                return Fail(diagnostic, "CDG_EDGE_ENDPOINT_UNKNOWN", "A dependency references a node that is not present in this graph.");
            if (!IsValidDependencyKind(edge.kind))
                return Fail(diagnostic, "CDG_DEPENDENCY_KIND_UNKNOWN", "The dependency kind is not supported.");
            if (edge.kind == DependencyKind::Conditional && edge.condition.empty())
                return Fail(diagnostic, "CDG_CONDITION_MISSING", "A conditional dependency must carry a typed condition reference.");
            if (edge.condition.size() > m_limits.maxIdentifierBytes)
                return Fail(diagnostic, "CDG_CONDITION_TOO_LARGE", "The condition reference exceeds the configured identifier limit.");
            for (const auto& existing : m_edges)
            {
                if (existing.prerequisite == edge.prerequisite && existing.dependent == edge.dependent)
                {
                    if (existing.kind == edge.kind && existing.condition == edge.condition &&
                        existing.requiresSuccessfulCompletion == edge.requiresSuccessfulCompletion)
                    {
                        ClearDiagnostic(diagnostic);
                        return true; // Idempotent insertion of the exact same relation.
                    }
                    return Fail(diagnostic, "CDG_CONFLICTING_PARALLEL_EDGES",
                        "The same endpoints already have a different dependency contract.");
                }
            }

            if (m_edges.size() >= m_limits.maxEdges)
                return Fail(diagnostic, "CDG_EDGE_LIMIT_EXCEEDED", "The graph edge limit has been reached.");

            m_edges.push_back(std::move(edge));
            m_outgoing[from->second].push_back(to->second);
            std::sort(m_outgoing[from->second].begin(), m_outgoing[from->second].end(),
                [this](auto a, auto b) { return m_nodes[a].id < m_nodes[b].id; });
            m_incoming[to->second].push_back(from->second);
            std::sort(m_incoming[to->second].begin(), m_incoming[to->second].end(),
                [this](auto a, auto b) { return m_nodes[a].id < m_nodes[b].id; });
            ++m_version;
            ClearDiagnostic(diagnostic);
            return true;
        }

        // Infer only explicit resource hazards. Unknown effects are not treated
        // as proof of independence; callers must supply metadata or serialize
        // conservatively outside this graph.
        [[nodiscard]] bool InferResourceDependencies(std::vector<Diagnostic>* diagnostics = nullptr)
        {
            std::unordered_map<std::string, std::vector<std::pair<std::size_t, AccessMode>>> priorUsers;
            std::vector<Edge> inferred;
            for (std::size_t i = 0; i < m_nodes.size(); ++i)
            {
                std::unordered_set<std::size_t> conflictingPrerequisites;
                for (const auto& access : m_nodes[i].resources)
                {
                    const auto found = priorUsers.find(access.resourceId);
                    if (found == priorUsers.end()) continue;
                    for (const auto& prior : found->second)
                        if (Conflicts(prior.second, access.mode))
                            conflictingPrerequisites.insert(prior.first);
                }
                std::vector<std::size_t> orderedPrerequisites(
                    conflictingPrerequisites.begin(), conflictingPrerequisites.end());
                std::sort(orderedPrerequisites.begin(), orderedPrerequisites.end());
                for (const auto prerequisite : orderedPrerequisites)
                {
                    const auto remaining = m_limits.maxEdges - (std::min)(m_edges.size(), m_limits.maxEdges);
                    if (inferred.size() >= remaining)
                    {
                        if (diagnostics) diagnostics->push_back(MakeDiagnostic(
                            "CDG_EDGE_LIMIT_EXCEEDED", "Resource inference would exceed the configured edge limit."));
                        return false;
                    }
                    inferred.push_back(Edge{m_nodes[prerequisite].id, m_nodes[i].id,
                        DependencyKind::ReadWrite, {}, true});
                }

                for (const auto& access : m_nodes[i].resources)
                    priorUsers[access.resourceId].push_back({i, access.mode});
            }

            // Validate the complete inferred batch before mutating the graph.
            if (inferred.size() > m_limits.maxEdges - (std::min)(m_edges.size(), m_limits.maxEdges))
            {
                if (diagnostics) diagnostics->push_back(MakeDiagnostic(
                    "CDG_EDGE_LIMIT_EXCEEDED", "Resource inference would exceed the configured edge limit."));
                return false;
            }
            for (const auto& candidate : inferred)
            {
                for (const auto& existing : m_edges)
                {
                    if (existing.prerequisite == candidate.prerequisite &&
                        existing.dependent == candidate.dependent &&
                        (existing.kind != candidate.kind || existing.condition != candidate.condition ||
                         existing.requiresSuccessfulCompletion != candidate.requiresSuccessfulCompletion))
                    {
                        auto d = MakeDiagnostic("CDG_CONFLICTING_PARALLEL_EDGES",
                            "Resource inference conflicts with an existing dependency contract.");
                        d.prerequisite = candidate.prerequisite;
                        d.dependent = candidate.dependent;
                        if (diagnostics) diagnostics->push_back(std::move(d));
                        return false;
                    }
                }
            }
            for (auto& edge : inferred)
            {
                Diagnostic diagnostic;
                if (!AddDependency(std::move(edge), &diagnostic))
                {
                    if (diagnostics) diagnostics->push_back(std::move(diagnostic));
                    return false;
                }
            }
            if (diagnostics) diagnostics->clear();
            return true;
        }

        [[nodiscard]] std::vector<Diagnostic> Validate() const
        {
            std::vector<Diagnostic> diagnostics;
            if (m_nodes.size() > m_limits.maxNodes)
                diagnostics.push_back(MakeDiagnostic("CDG_NODE_LIMIT_EXCEEDED", "The graph exceeds its configured node limit."));
            if (m_edges.size() > m_limits.maxEdges)
                diagnostics.push_back(MakeDiagnostic("CDG_EDGE_LIMIT_EXCEEDED", "The graph exceeds its configured edge limit."));

            for (const auto& edge : m_edges)
            {
                if (m_indexById.find(edge.prerequisite) == m_indexById.end() ||
                    m_indexById.find(edge.dependent) == m_indexById.end())
                {
                    auto d = MakeDiagnostic("CDG_EDGE_ENDPOINT_UNKNOWN", "A dependency endpoint is missing.");
                    d.prerequisite = edge.prerequisite;
                    d.dependent = edge.dependent;
                    diagnostics.push_back(std::move(d));
                }
                if (edge.kind == DependencyKind::Conditional && edge.condition.empty())
                {
                    auto d = MakeDiagnostic("CDG_CONDITION_MISSING", "A conditional dependency has no condition reference.");
                    d.prerequisite = edge.prerequisite;
                    d.dependent = edge.dependent;
                    diagnostics.push_back(std::move(d));
                }
            }
            return diagnostics;
        }

        [[nodiscard]] bool BuildPlan(Plan& plan, std::vector<Diagnostic>* diagnostics = nullptr) const
        {
            plan = {};
            if (diagnostics) diagnostics->clear();
            auto validation = Validate();
            if (!validation.empty())
            {
                if (diagnostics) *diagnostics = std::move(validation);
                return false;
            }

            // A conditional branch must be resolved by a trusted owner before a
            // concrete executable plan can be issued.
            for (const auto& edge : m_edges)
            {
                if (edge.kind == DependencyKind::Conditional)
                {
                    auto d = MakeDiagnostic("CDG_CONDITION_UNRESOLVED",
                        "Conditional dependency has not been evaluated by its trusted condition provider.");
                    d.prerequisite = edge.prerequisite;
                    d.dependent = edge.dependent;
                    if (diagnostics) diagnostics->push_back(std::move(d));
                    return false;
                }
            }

            std::vector<std::size_t> indegree(m_nodes.size(), 0);
            for (std::size_t i = 0; i < m_nodes.size(); ++i)
                indegree[i] = m_incoming[i].size();

            // Stable lexical node-ID ordering is independent of hash-table order.
            auto compare = [this](std::size_t a, std::size_t b)
            {
                if (m_nodes[a].sourceOrder != m_nodes[b].sourceOrder)
                    return m_nodes[a].sourceOrder > m_nodes[b].sourceOrder;
                return m_nodes[a].id > m_nodes[b].id;
            };
            std::priority_queue<std::size_t, std::vector<std::size_t>, decltype(compare)> ready(compare);
            for (std::size_t i = 0; i < m_nodes.size(); ++i)
                if (indegree[i] == 0) ready.push(i);

            std::vector<std::size_t> orderedIndices;
            orderedIndices.reserve(m_nodes.size());
            while (!ready.empty())
            {
                const auto current = ready.top();
                ready.pop();
                orderedIndices.push_back(current);
                for (const auto dependent : m_outgoing[current])
                    if (--indegree[dependent] == 0) ready.push(dependent);
            }

            if (orderedIndices.size() != m_nodes.size())
            {
                auto d = MakeDiagnostic("CDG_CYCLE_DETECTED",
                    "The dependency graph contains a directed cycle; no executable plan was produced.");
                d.path = FindCyclePath();
                if (diagnostics) diagnostics->push_back(std::move(d));
                return false;
            }

            plan.graphVersion = m_version;
            plan.fingerprint = ComputeFingerprint();
            plan.executable = true;
            plan.orderedNodeIds.reserve(orderedIndices.size());
            for (const auto index : orderedIndices)
                plan.orderedNodeIds.push_back(m_nodes[index].id);

            BuildIndependentWaves(orderedIndices, plan.independentWaves);
            if (diagnostics) diagnostics->clear();
            return true;
        }

        [[nodiscard]] bool IsPlanCurrent(const Plan& plan) const
        {
            return plan.executable && plan.graphVersion == m_version &&
                plan.fingerprint == ComputeFingerprint();
        }

        [[nodiscard]] std::vector<std::string> DirectPrerequisites(std::string_view id) const
        {
            return DirectQuery(id, m_incoming);
        }

        [[nodiscard]] std::vector<std::string> DirectDependents(std::string_view id) const
        {
            return DirectQuery(id, m_outgoing);
        }

        [[nodiscard]] std::vector<std::string> TransitivePrerequisites(std::string_view id) const
        {
            return TransitiveQuery(id, m_incoming);
        }

        [[nodiscard]] std::vector<std::string> TransitiveDependents(std::string_view id) const
        {
            return TransitiveQuery(id, m_outgoing);
        }

        [[nodiscard]] std::size_t NodeCount() const noexcept { return m_nodes.size(); }
        [[nodiscard]] std::size_t EdgeCount() const noexcept { return m_edges.size(); }
        [[nodiscard]] std::uint64_t Version() const noexcept { return m_version; }

        // Compatibility surface for the existing SceneCommandProcessor path.
        struct Node
        {
            std::size_t commandIndex = 0;
            std::vector<std::size_t> dependents;
            std::size_t indegree = 0;
        };

        [[nodiscard]] bool AddCommand(std::size_t commandIndex,
            std::string commandType = "SceneCommand")
        {
            if (m_legacyIndexByCommand.contains(commandIndex)) return false;
            NodeDescriptor descriptor;
            descriptor.id = CommandNodeId(commandIndex);
            descriptor.commandType = std::move(commandType);
            descriptor.sourceOrder = commandIndex;
            // SceneCommand currently exposes no authoritative resource-effect
            // metadata. Keep the node conservative until its owner supplies it.
            descriptor.effectsKnown = false;
            descriptor.parallelSafe = false;
            if (!AddNode(std::move(descriptor))) return false;
            m_legacyIndexByCommand.emplace(commandIndex, m_legacyNodes.size());
            m_legacyNodes.push_back(Node{commandIndex});
            return true;
        }

        [[nodiscard]] bool AddDependency(std::size_t prerequisite, std::size_t dependent)
        {
            const auto from = m_legacyIndexByCommand.find(prerequisite);
            const auto to = m_legacyIndexByCommand.find(dependent);
            if (from == m_legacyIndexByCommand.end() || to == m_legacyIndexByCommand.end() ||
                from->second == to->second) return false;
            const auto typed = AddDependency(Edge{CommandNodeId(prerequisite),
                CommandNodeId(dependent), DependencyKind::Ordering, {}, true});
            if (!typed) return false;
            auto& edges = m_legacyNodes[from->second].dependents;
            if (std::find(edges.begin(), edges.end(), to->second) != edges.end()) return true;
            edges.push_back(to->second);
            ++m_legacyNodes[to->second].indegree;
            return true;
        }

        [[nodiscard]] bool BuildExecutionOrder(std::vector<std::size_t>& order,
            std::string* error = nullptr) const
        {
            order.clear();
            Plan plan;
            std::vector<Diagnostic> diagnostics;
            if (!BuildPlan(plan, &diagnostics))
            {
                if (error)
                {
                    *error = diagnostics.empty()
                        ? "Command dependency graph could not produce an executable plan."
                        : diagnostics.front().code + ": " + diagnostics.front().message;
                }
                return false;
            }

            order.reserve(plan.orderedNodeIds.size());
            for (const auto& id : plan.orderedNodeIds)
            {
                constexpr std::string_view prefix = "scene-command/";
                if (id.compare(0, prefix.size(), prefix) != 0)
                {
                    order.clear();
                    if (error) *error = "Legacy command node has an invalid stable identifier.";
                    return false;
                }
                try
                {
                    const auto index = static_cast<std::size_t>(std::stoull(id.substr(prefix.size())));
                    if (m_legacyIndexByCommand.find(index) == m_legacyIndexByCommand.end())
                    {
                        order.clear();
                        if (error) *error = "Dependency plan references an unknown command index.";
                        return false;
                    }
                    order.push_back(index);
                }
                catch (...)
                {
                    order.clear();
                    if (error) *error = "Dependency plan contains a malformed command index.";
                    return false;
                }
            }
            if (error) error->clear();
            return true;
        }

        [[nodiscard]] std::size_t CommandCount() const noexcept { return m_legacyNodes.size(); }

        [[nodiscard]] static CommandDependencyGraph FromCommands(
            const std::vector<SceneCommand>& commands)
        {
            CommandDependencyGraph graph;
            for (std::size_t i = 0; i < commands.size(); ++i)
                (void)graph.AddCommand(i, CommandKindName(commands[i].kind));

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

        [[nodiscard]] static std::string CommandNodeId(std::size_t index)
        {
            return "scene-command/" + std::to_string(index);
        }

        [[nodiscard]] static std::string CommandKindName(SceneCommandKind kind)
        {
            switch (kind)
            {
            case SceneCommandKind::CreateEntity: return "CreateEntity";
            case SceneCommandKind::RenameEntity: return "RenameEntity";
            case SceneCommandKind::SetPosition: return "SetPosition";
            case SceneCommandKind::Translate: return "Translate";
            case SceneCommandKind::SetRotation: return "SetRotation";
            case SceneCommandKind::SetScale: return "SetScale";
            case SceneCommandKind::ResetTransform: return "ResetTransform";
            }
            return "UnknownSceneCommand";
        }

        static bool IsValidAccessMode(AccessMode mode) noexcept
        {
            switch (mode)
            {
            case AccessMode::Read: case AccessMode::Write: case AccessMode::Create:
            case AccessMode::Delete: case AccessMode::Acquire: case AccessMode::Release: return true;
            }
            return false;
        }

        static bool IsValidDependencyKind(DependencyKind kind) noexcept
        {
            switch (kind)
            {
            case DependencyKind::Ordering: case DependencyKind::Data: case DependencyKind::Resource:
            case DependencyKind::Lifecycle: case DependencyKind::ReadWrite: case DependencyKind::Completion:
            case DependencyKind::Conditional: case DependencyKind::Cleanup: return true;
            }
            return false;
        }

        static bool Conflicts(AccessMode a, AccessMode b) noexcept
        {
            return a != AccessMode::Read || b != AccessMode::Read;
        }

        static bool Fail(Diagnostic* diagnostic, std::string code, std::string message)
        {
            if (diagnostic)
            {
                *diagnostic = {};
                diagnostic->code = std::move(code);
                diagnostic->message = std::move(message);
                diagnostic->severity = Severity::Error;
            }
            return false;
        }

        static void ClearDiagnostic(Diagnostic* diagnostic)
        {
            if (diagnostic) *diagnostic = {};
        }

        static Diagnostic MakeDiagnostic(std::string code, std::string message)
        {
            Diagnostic d;
            d.code = std::move(code);
            d.message = std::move(message);
            return d;
        }

        [[nodiscard]] std::vector<std::string> DirectQuery(
            std::string_view id, const std::vector<std::vector<std::size_t>>& adjacency) const
        {
            const auto found = m_indexById.find(std::string(id));
            if (found == m_indexById.end()) return {};
            std::vector<std::string> result;
            for (const auto index : adjacency[found->second]) result.push_back(m_nodes[index].id);
            std::sort(result.begin(), result.end());
            return result;
        }

        [[nodiscard]] std::vector<std::string> TransitiveQuery(
            std::string_view id, const std::vector<std::vector<std::size_t>>& adjacency) const
        {
            const auto found = m_indexById.find(std::string(id));
            if (found == m_indexById.end()) return {};
            std::vector<bool> visited(m_nodes.size(), false);
            std::vector<std::size_t> pending{found->second};
            visited[found->second] = true;
            while (!pending.empty())
            {
                const auto current = pending.back();
                pending.pop_back();
                for (const auto next : adjacency[current])
                {
                    if (!visited[next])
                    {
                        visited[next] = true;
                        pending.push_back(next);
                    }
                }
            }
            std::vector<std::string> result;
            for (std::size_t i = 0; i < visited.size(); ++i)
                if (visited[i] && i != found->second) result.push_back(m_nodes[i].id);
            std::sort(result.begin(), result.end());
            return result;
        }

        [[nodiscard]] std::vector<std::string> FindCyclePath() const
        {
            enum class Mark : std::uint8_t { Unvisited, Visiting, Done };
            struct Frame { std::size_t node; std::size_t nextEdge; };
            std::vector<Mark> marks(m_nodes.size(), Mark::Unvisited);
            std::vector<Frame> stack;
            std::vector<std::string> cycle;
            std::vector<std::size_t> stable(m_nodes.size());
            for (std::size_t i = 0; i < stable.size(); ++i) stable[i] = i;
            std::sort(stable.begin(), stable.end(),
                [this](auto a, auto b) { return m_nodes[a].id < m_nodes[b].id; });

            for (const auto start : stable)
            {
                if (marks[start] != Mark::Unvisited) continue;
                marks[start] = Mark::Visiting;
                stack.push_back({start, 0});
                while (!stack.empty())
                {
                    auto& frame = stack.back();
                    if (frame.nextEdge >= m_outgoing[frame.node].size())
                    {
                        marks[frame.node] = Mark::Done;
                        stack.pop_back();
                        continue;
                    }
                    const auto next = m_outgoing[frame.node][frame.nextEdge++];
                    if (marks[next] == Mark::Unvisited)
                    {
                        marks[next] = Mark::Visiting;
                        stack.push_back({next, 0});
                    }
                    else if (marks[next] == Mark::Visiting)
                    {
                        const auto begin = std::find_if(stack.begin(), stack.end(),
                            [next](const Frame& item) { return item.node == next; });
                        for (auto it = begin; it != stack.end(); ++it)
                            cycle.push_back(m_nodes[it->node].id);
                        cycle.push_back(m_nodes[next].id);
                        return cycle;
                    }
                }
            }
            return cycle;
        }

        [[nodiscard]] std::uint64_t ComputeFingerprint() const
        {
            std::uint64_t hash = 14695981039346656037ull;
            const auto append = [&hash](std::string_view value)
            {
                for (const unsigned char ch : value) { hash ^= ch; hash *= 1099511628211ull; }
                hash ^= 0xffu;
                hash *= 1099511628211ull;
            };
            std::vector<const NodeDescriptor*> nodes;
            nodes.reserve(m_nodes.size());
            for (const auto& node : m_nodes) nodes.push_back(&node);
            std::sort(nodes.begin(), nodes.end(), [](auto a, auto b) { return a->id < b->id; });
            for (const auto* node : nodes)
            {
                append(node->id); append(node->commandType); append(node->definitionRef);
                append(node->definitionVersion); append(node->targetId);
                append(std::to_string(node->sourceOrder));
                append(node->effectsKnown ? "1" : "0");
                append(node->parallelSafe ? "1" : "0");
                for (const auto& resource : node->resources)
                {
                    append(resource.resourceId);
                    append(std::to_string(static_cast<unsigned>(resource.mode)));
                }
            }
            std::vector<Edge> edges = m_edges;
            std::sort(edges.begin(), edges.end(), [](const Edge& a, const Edge& b)
            {
                if (a.prerequisite != b.prerequisite) return a.prerequisite < b.prerequisite;
                if (a.dependent != b.dependent) return a.dependent < b.dependent;
                if (a.kind != b.kind) return a.kind < b.kind;
                return a.condition < b.condition;
            });
            for (const auto& edge : edges)
            {
                append(edge.prerequisite); append(edge.dependent);
                append(std::to_string(static_cast<unsigned>(edge.kind)));
                append(edge.condition);
                append(edge.requiresSuccessfulCompletion ? "1" : "0");
            }
            return hash;
        }

        void BuildIndependentWaves(const std::vector<std::size_t>& ordered,
            std::vector<std::vector<std::string>>& waves) const
        {
            std::vector<std::size_t> level(m_nodes.size(), 0);
            for (const auto current : ordered)
            {
                for (const auto dependent : m_outgoing[current])
                    level[dependent] = (std::max)(level[dependent], level[current] + 1);
            }
            std::size_t maxLevel = 0;
            for (const auto value : level) maxLevel = (std::max)(maxLevel, value);
            for (std::size_t wave = 0; wave <= maxLevel && !m_nodes.empty(); ++wave)
            {
                std::vector<std::string> candidates;
                for (std::size_t i = 0; i < m_nodes.size(); ++i)
                    if (level[i] == wave) candidates.push_back(m_nodes[i].id);
                std::sort(candidates.begin(), candidates.end());

                std::vector<std::string> safeGroup;
                const auto flushSafeGroup = [&]()
                {
                    if (!safeGroup.empty())
                    {
                        waves.push_back(std::move(safeGroup));
                        safeGroup.clear();
                    }
                };
                for (const auto& candidate : candidates)
                {
                    const auto& node = m_nodes[m_indexById.at(candidate)];
                    bool canJoinGroup = node.parallelSafe && node.effectsKnown;
                    if (canJoinGroup)
                    {
                        for (const auto& accepted : safeGroup)
                        {
                            const auto& other = m_nodes[m_indexById.at(accepted)];
                            for (const auto& a : node.resources)
                                for (const auto& b : other.resources)
                                    if (a.resourceId == b.resourceId && Conflicts(a.mode, b.mode))
                                        canJoinGroup = false;
                        }
                    }
                    if (canJoinGroup)
                    {
                        safeGroup.push_back(candidate);
                    }
                    else
                    {
                        flushSafeGroup();
                        // Preserve every node in the plan. Unknown effects or
                        // resource conflicts become conservative singleton waves.
                        waves.push_back({candidate});
                    }
                }
                flushSafeGroup();
            }
        }

        Limits m_limits;
        std::uint64_t m_version = 0;
        std::vector<NodeDescriptor> m_nodes;
        std::vector<Edge> m_edges;
        std::unordered_map<std::string, std::size_t> m_indexById;
        std::vector<std::vector<std::size_t>> m_outgoing;
        std::vector<std::vector<std::size_t>> m_incoming;
        std::unordered_map<std::size_t, std::size_t> m_legacyIndexByCommand;
        std::vector<Node> m_legacyNodes;
    };
}
