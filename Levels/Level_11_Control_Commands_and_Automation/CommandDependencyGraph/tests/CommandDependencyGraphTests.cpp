#include "GPlatform/Scene/CommandDependencyGraph.hpp"

#include <cassert>
#include <cstddef>
#include <string>
#include <vector>

using namespace GPlatform::Scene;

int main()
{
    {
        CommandDependencyGraph graph;
        assert(graph.AddCommand(0));
        assert(graph.AddCommand(1));
        assert(graph.AddCommand(2));
        assert(graph.AddDependency(2, 1));
        assert(graph.AddDependency(1, 0));
        std::vector<std::size_t> order;
        std::string error;
        assert(graph.BuildExecutionOrder(order, &error));
        assert((order == std::vector<std::size_t>{2, 1, 0}));
        assert(error.empty());
    }
    {
        CommandDependencyGraph graph;
        assert(graph.AddCommand(10));
        assert(graph.AddCommand(11));
        assert(graph.AddDependency(10, 11));
        assert(graph.AddDependency(11, 10));
        std::vector<std::size_t> order{99};
        std::string error;
        assert(!graph.BuildExecutionOrder(order, &error));
        assert(order.empty());
        assert(!error.empty());
    }
    {
        CommandDependencyGraph graph;
        assert(graph.AddCommand(4));
        assert(!graph.AddCommand(4));
        assert(!graph.AddDependency(4, 99));
    }
    {
        std::vector<SceneCommand> commands(4);
        commands[0].kind = SceneCommandKind::SetPosition;
        commands[1].kind = SceneCommandKind::CreateEntity;
        commands[2].kind = SceneCommandKind::RenameEntity;
        commands[3].kind = SceneCommandKind::SetScale;
        const auto graph = CommandDependencyGraph::FromCommands(commands);
        std::vector<std::size_t> order;
        assert(graph.BuildExecutionOrder(order));
        assert((order == std::vector<std::size_t>{0, 1, 2, 3}));
        CommandDependencyGraph::Plan typedPlan;
        assert(graph.BuildPlan(typedPlan));
        assert(typedPlan.executable);
        assert(typedPlan.orderedNodeIds.size() == commands.size());
        assert(graph.EdgeCount() > 0);
        assert(typedPlan.orderedNodeIds.front() == "scene-command/0");
        // Create is a prerequisite of all following operations on its entity.
        // The graph's topological plan remains deterministic and source-stable.
    }

    // Typed graph: stable IDs, typed edges, deterministic plan and closure queries.
    {
        CommandDependencyGraph graph;
        using Descriptor = CommandDependencyGraph::NodeDescriptor;
        assert(graph.AddNode(Descriptor{.id="node-c", .commandType="Transform"}));
        assert(graph.AddNode(Descriptor{.id="node-a", .commandType="Create"}));
        assert(graph.AddNode(Descriptor{.id="node-b", .commandType="Read"}));
        assert(graph.AddDependency({"node-a", "node-b", CommandDependencyGraph::DependencyKind::Data}));
        assert(graph.AddDependency({"node-b", "node-c", CommandDependencyGraph::DependencyKind::Completion}));
        assert(!graph.AddNode(Descriptor{.id="node-a", .commandType="Duplicate"}));

        CommandDependencyGraph::Plan plan;
        std::vector<CommandDependencyGraph::Diagnostic> diagnostics;
        assert(graph.BuildPlan(plan, &diagnostics));
        assert(diagnostics.empty());
        assert((plan.orderedNodeIds == std::vector<std::string>{"node-a", "node-b", "node-c"}));
        assert(plan.executable);
        assert(graph.IsPlanCurrent(plan));
        assert((graph.DirectPrerequisites("node-c") == std::vector<std::string>{"node-b"}));
        assert((graph.TransitivePrerequisites("node-c") == std::vector<std::string>{"node-a", "node-b"}));
        assert((graph.TransitiveDependents("node-a") == std::vector<std::string>{"node-b", "node-c"}));
        assert(graph.AddNode(Descriptor{.id="node-d", .commandType="Independent"}));
        assert(!graph.IsPlanCurrent(plan));
    }
    // Exact duplicate edges are idempotent; conflicting edge semantics are rejected.
    {
        CommandDependencyGraph graph;
        using Kind = CommandDependencyGraph::DependencyKind;
        assert(graph.AddNode({.id="a", .commandType="A"}));
        assert(graph.AddNode({.id="b", .commandType="B"}));
        assert(graph.AddDependency({"a", "b", Kind::Ordering}));
        assert(graph.AddDependency({"a", "b", Kind::Ordering}));
        CommandDependencyGraph::Diagnostic diagnostic;
        assert(!graph.AddDependency({"a", "b", Kind::Data}, &diagnostic));
        assert(diagnostic.code == "CDG_CONFLICTING_PARALLEL_EDGES");
        assert(graph.EdgeCount() == 1);
    }
    // Resource inference orders write/read hazards but keeps read/read independent.
    {
        CommandDependencyGraph graph;
        using Access = CommandDependencyGraph::AccessMode;
        using Descriptor = CommandDependencyGraph::NodeDescriptor;
        assert(graph.AddNode(Descriptor{.id="writer", .commandType="Write",
            .resources={{"asset:42", Access::Write}}, .effectsKnown=true, .parallelSafe=true}));
        assert(graph.AddNode(Descriptor{.id="reader", .commandType="Read",
            .resources={{"asset:42", Access::Read}}, .effectsKnown=true, .parallelSafe=true}));
        assert(graph.AddNode(Descriptor{.id="reader-2", .commandType="Read",
            .resources={{"asset:42", Access::Read}}, .effectsKnown=true, .parallelSafe=true}));
        assert(graph.InferResourceDependencies());
        assert(graph.EdgeCount() == 2);
        CommandDependencyGraph::Plan plan;
        assert(graph.BuildPlan(plan));
        assert((plan.orderedNodeIds == std::vector<std::string>{"writer", "reader", "reader-2"}));
        assert(plan.independentWaves.size() >= 2);
    }
    {
        CommandDependencyGraph graph;
        using Access = CommandDependencyGraph::AccessMode;
        using Descriptor = CommandDependencyGraph::NodeDescriptor;
        assert(graph.AddNode(Descriptor{.id="read-a", .commandType="Read",
            .resources={{"asset:shared", Access::Read}}, .effectsKnown=true, .parallelSafe=true}));
        assert(graph.AddNode(Descriptor{.id="read-b", .commandType="Read",
            .resources={{"asset:shared", Access::Read}}, .effectsKnown=true, .parallelSafe=true}));
        CommandDependencyGraph::Plan plan;
        assert(graph.BuildPlan(plan));
        assert(plan.independentWaves.size() == 1);
        assert(plan.independentWaves.front().size() == 2);
    }
    // Cycle diagnostics include a closed, human-readable node path and never leak a partial plan.
    {
        CommandDependencyGraph graph;
        using Kind = CommandDependencyGraph::DependencyKind;
        assert(graph.AddNode({.id="a", .commandType="A"}));
        assert(graph.AddNode({.id="b", .commandType="B"}));
        assert(graph.AddNode({.id="c", .commandType="C"}));
        assert(graph.AddDependency({"a", "b", Kind::Ordering}));
        assert(graph.AddDependency({"b", "c", Kind::Ordering}));
        assert(graph.AddDependency({"c", "a", Kind::Ordering}));
        CommandDependencyGraph::Plan plan;
        plan.executable = true;
        std::vector<CommandDependencyGraph::Diagnostic> diagnostics;
        assert(!graph.BuildPlan(plan, &diagnostics));
        assert(!plan.executable);
        assert(plan.orderedNodeIds.empty());
        assert(diagnostics.size() == 1);
        assert(diagnostics.front().code == "CDG_CYCLE_DETECTED");
        assert(diagnostics.front().path.size() >= 4);
        assert(diagnostics.front().path.front() == diagnostics.front().path.back());
    }
    // Conditional dependencies cannot silently pass before trusted evaluation.
    {
        CommandDependencyGraph graph;
        using Kind = CommandDependencyGraph::DependencyKind;
        assert(graph.AddNode({.id="condition", .commandType="Decision"}));
        assert(graph.AddNode({.id="branch", .commandType="Branch"}));
        assert(graph.AddDependency({"condition", "branch", Kind::Conditional, "condition-token"}));
        CommandDependencyGraph::Plan plan;
        std::vector<CommandDependencyGraph::Diagnostic> diagnostics;
        assert(!graph.BuildPlan(plan, &diagnostics));
        assert(diagnostics.front().code == "CDG_CONDITION_UNRESOLVED");
    }
    // Input validation rejects unknown endpoints, self edges, missing condition IDs and invalid limits.
    {
        CommandDependencyGraph graph;
        CommandDependencyGraph::Diagnostic diagnostic;
        assert(!graph.AddNode({.id="", .commandType="Invalid"}, &diagnostic));
        assert(diagnostic.code == "CDG_NODE_ID_INVALID");
        assert(graph.AddNode({.id="valid", .commandType="Valid"}));
        assert(!graph.AddDependency({"valid", "missing"}, &diagnostic));
        assert(diagnostic.code == "CDG_EDGE_ENDPOINT_UNKNOWN");
        assert(!graph.AddDependency({"valid", "valid"}, &diagnostic));
        assert(diagnostic.code == "CDG_SELF_DEPENDENCY");
        assert(!graph.AddDependency({"valid", "valid-2",
            CommandDependencyGraph::DependencyKind::Conditional}, &diagnostic));
    }

    // Empty graphs are valid and produce a current, empty executable plan.
    {
        CommandDependencyGraph graph;
        CommandDependencyGraph::Plan plan;
        assert(graph.BuildPlan(plan));
        assert(plan.executable);
        assert(plan.orderedNodeIds.empty());
        assert(graph.IsPlanCurrent(plan));
    }
    // Configured graph limits fail closed before accepting additional nodes.
    {
        CommandDependencyGraph::Limits limits;
        limits.maxNodes = 1;
        CommandDependencyGraph graph(limits);
        assert(graph.AddNode({.id="one", .commandType="One"}));
        CommandDependencyGraph::Diagnostic diagnostic;
        assert(!graph.AddNode({.id="two", .commandType="Two"}, &diagnostic));
        assert(diagnostic.code == "CDG_NODE_LIMIT_EXCEEDED");
        assert(graph.NodeCount() == 1);
    }

    // Missing effect declarations never become a false parallel-safety claim.
    {
        CommandDependencyGraph graph;
        assert(graph.AddNode({.id="unknown-a", .commandType="Unknown"}));
        assert(graph.AddNode({.id="unknown-b", .commandType="Unknown"}));
        CommandDependencyGraph::Plan plan;
        assert(graph.BuildPlan(plan));
        assert(plan.independentWaves.size() == 2);
        assert(plan.independentWaves[0].size() == 1);
        assert(plan.independentWaves[1].size() == 1);
    }
    return 0;
}
