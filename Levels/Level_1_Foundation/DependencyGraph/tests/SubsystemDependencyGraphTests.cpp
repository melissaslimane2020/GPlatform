#include "GPlatform/Core/SubsystemDependencyGraph.hpp"
#include "GPlatform/Scene/SceneDependencyGraph.hpp"

#include <cassert>
#include <string>
#include <vector>

using GPlatform::Core::SubsystemDependencyGraph;
using GPlatform::Scene::SceneDependencyGraph;

int main()
{
    {
        SubsystemDependencyGraph graph;
        std::vector<std::string> calls;
        assert(graph.Register("renderer", {"scene"}, [&] { calls.push_back("init-renderer"); return true; },
            [&] { calls.push_back("stop-renderer"); }));
        assert(graph.Register("scene", {"resources"}, [&] { calls.push_back("init-scene"); return true; },
            [&] { calls.push_back("stop-scene"); }));
        assert(graph.Register("resources", {}, [&] { calls.push_back("init-resources"); return true; },
            [&] { calls.push_back("stop-resources"); }));
        assert(graph.Initialize());
        assert(graph.IsRunning());
        assert((graph.InitializationOrder() == std::vector<std::string>{"resources", "scene", "renderer"}));
        graph.Shutdown();
        assert(!graph.IsRunning());
        assert((calls == std::vector<std::string>{
            "init-resources", "init-scene", "init-renderer",
            "stop-renderer", "stop-scene", "stop-resources"}));
    }

    {
        SubsystemDependencyGraph graph;
        assert(graph.Register("audio", {"missing"}, [] { return true; }));
        std::string error;
        assert(!graph.Initialize(&error));
        assert(error.find("Unknown dependency") != std::string::npos);
        assert(!graph.IsRunning());
    }

    {
        SubsystemDependencyGraph graph;
        assert(graph.Register("a", {"b"}, [] { return true; }));
        assert(graph.Register("b", {"a"}, [] { return true; }));
        std::string error;
        assert(!graph.Initialize(&error));
        assert(error.find("cycle") != std::string::npos);
    }

    {
        SubsystemDependencyGraph graph;
        std::vector<std::string> calls;
        assert(graph.Register("base", {}, [&] { calls.push_back("base+"); return true; },
            [&] { calls.push_back("base-"); }));
        assert(graph.Register("dependent", {"base"}, [&] { calls.push_back("dependent+"); return false; },
            [&] { calls.push_back("dependent-"); }));
        assert(!graph.Initialize());
        assert(!graph.IsRunning());
        assert(graph.StartedCount() == 0);
        assert((calls == std::vector<std::string>{"base+", "dependent+", "base-"}));
    }

    {
        SubsystemDependencyGraph graph;
        assert(graph.Register("only", {}, [] { return true; }));
        assert(graph.Initialize());
        assert(!graph.Register("late", {}, [] { return true; }));
        graph.Shutdown();
        graph.Clear();
        assert(graph.Register("late", {}, [] { return true; }));
        assert(graph.Initialize());
        graph.Shutdown();
    }

    // Scene graph: transitive dependency ordering and safe reverse teardown.
    {
        SceneDependencyGraph graph;
        std::string error;
        assert(graph.RegisterScene("base", &error));
        assert(graph.RegisterScene("lighting", &error));
        assert(graph.RegisterScene("level", &error));
        assert(graph.RegisterScene("cinematic", &error));
        assert(graph.AddDependency("lighting", "base", &error));
        assert(graph.AddDependency("level", "lighting", &error));
        assert(graph.AddDependency("cinematic", "level", &error));

        std::vector<std::string> order;
        assert(graph.BuildLoadOrder("cinematic", order, &error));
        assert((order == std::vector<std::string>{"base", "lighting", "level", "cinematic"}));

        std::vector<std::string> unloadOrder;
        assert(graph.BuildUnloadOrder("lighting", unloadOrder, &error));
        assert((unloadOrder == std::vector<std::string>{"cinematic", "level", "lighting"}));

        assert((graph.DependenciesOf("level") == std::vector<std::string>{"lighting"}));
        assert((graph.DependentsOf("level") == std::vector<std::string>{"cinematic"}));
        assert(!graph.UnregisterScene("lighting", &error));
        assert(error.find("still requires it") != std::string::npos);
    }

    // Reject unknown nodes, duplicate edges, self-edges and cycles atomically.
    {
        SceneDependencyGraph graph;
        std::string error;
        assert(graph.RegisterScene("A", &error));
        assert(graph.RegisterScene("B", &error));
        assert(graph.RegisterScene("C", &error));
        assert(!graph.AddDependency("A", "missing", &error));
        assert(!graph.AddDependency("A", "A", &error));
        assert(graph.AddDependency("A", "B", &error));
        assert(!graph.AddDependency("A", "B", &error));
        assert(graph.AddDependency("B", "C", &error));
        assert(!graph.AddDependency("C", "A", &error));
        std::vector<std::string> order;
        assert(graph.BuildLoadOrder("A", order, &error));
        assert((order == std::vector<std::string>{"C", "B", "A"}));
        assert(graph.RemoveDependency("A", "B", &error));
        assert(graph.UnregisterScene("B", &error));
        assert(!graph.Contains("B"));
    }

    return 0;
}
