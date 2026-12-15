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
        // Create is a prerequisite of all following operations on its entity.
        // The graph's topological plan remains deterministic and source-stable.
    }
    return 0;
}
