#include "GPlatform/Core/SubsystemDependencyGraph.hpp"

#include <cassert>
#include <string>
#include <vector>

using GPlatform::Core::SubsystemDependencyGraph;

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
    return 0;
}
