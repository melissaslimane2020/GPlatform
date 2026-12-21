#include "GPlatform/Editor/ApplicationCompositionRoot.hpp"

#ifdef NDEBUG
#undef NDEBUG
#endif

#include <cassert>
#include <stdexcept>
#include <string>
#include <vector>

using GPlatform::Editor::ApplicationCompositionRoot;

int main()
{
    {
        ApplicationCompositionRoot root;
        std::vector<std::string> trace;
        assert(root.AddStage("engine",
            [&] { trace.emplace_back("engine+"); return true; },
            [&] { trace.emplace_back("engine-"); }));
        assert(root.AddStage("game",
            [&] { trace.emplace_back("game+"); return true; },
            [&] { trace.emplace_back("game-"); }));
        assert(root.AddStage("scene",
            [&] { trace.emplace_back("scene+"); return true; },
            [&] { trace.emplace_back("scene-"); }));
        assert(root.Initialize());
        assert(root.GetState() == ApplicationCompositionRoot::State::Running);
        assert(root.GetInitializedStageCount() == 3);
        root.Shutdown();
        root.Shutdown();
        const std::vector<std::string> expected{
            "engine+", "game+", "scene+", "scene-", "game-", "engine-"};
        assert(trace == expected);
        assert(root.GetState() == ApplicationCompositionRoot::State::Stopped);
    }

    {
        ApplicationCompositionRoot root;
        std::vector<std::string> trace;
        assert(root.AddStage("engine",
            [&] { trace.emplace_back("engine+"); return true; },
            [&] { trace.emplace_back("engine-"); }));
        assert(root.AddStage("game",
            [&] { trace.emplace_back("game+"); return false; },
            [&] { trace.emplace_back("game-"); }));
        assert(!root.Initialize());
        const std::vector<std::string> expected{"engine+", "game+", "engine-"};
        assert(trace == expected);
        assert(root.GetState() == ApplicationCompositionRoot::State::Failed);
        assert(root.GetInitializedStageCount() == 0);
        root.Shutdown();
        assert(root.GetState() == ApplicationCompositionRoot::State::Stopped);
    }

    {
        ApplicationCompositionRoot root;
        int starts = 0;
        int stops = 0;
        assert(root.AddStage("restartable",
            [&] { ++starts; return true; },
            [&] { ++stops; }));
        assert(root.Initialize());
        root.Shutdown();
        assert(root.Initialize());
        root.Shutdown();
        assert(starts == 2);
        assert(stops == 2);
    }

    {
        ApplicationCompositionRoot root;
        assert(root.AddStage("throws",
            []() -> bool { throw std::runtime_error("injected failure"); },
            [] {}));
        assert(!root.Initialize());
        assert(root.GetLastError().find("injected failure") != std::string::npos);
        assert(root.GetInitializedStageCount() == 0);
    }

    {
        ApplicationCompositionRoot root;
        int attempts = 0;
        int shutdowns = 0;
        assert(root.AddStage("recoverable",
            [&] { return ++attempts > 1; },
            [&] { ++shutdowns; }));
        assert(!root.Initialize());
        assert(root.GetState() == ApplicationCompositionRoot::State::Failed);
        root.Shutdown();
        assert(root.Initialize());
        root.Shutdown();
        assert(attempts == 2);
        assert(shutdowns == 1);
    }

    {
        ApplicationCompositionRoot root;
        std::vector<std::string> trace;
        assert(root.AddStage("first",
            [&] { return true; },
            [&] { trace.emplace_back("first-"); }));
        assert(root.AddStage("throwing shutdown",
            [&] { return true; },
            [&] {
                trace.emplace_back("throw-");
                throw std::runtime_error("injected shutdown failure");
            }));
        assert(root.AddStage("last",
            [&] { return true; },
            [&] { trace.emplace_back("last-"); }));
        assert(root.Initialize());
        root.Shutdown();
        const std::vector<std::string> expected{"last-", "throw-", "first-"};
        assert(trace == expected);
        assert(root.GetState() == ApplicationCompositionRoot::State::Stopped);
    }

    return 0;
}
