#include "GPlatform/Scene/MultiWorldManager.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace
{
    using namespace GPlatform::Scene;
    struct WorldCounter { int value = 0; };

    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    void TestIndependentWorldExecutionAndIsolation()
    {
        MultiWorldManager manager(nullptr, 4);
        Require(manager.CreateWorld("overworld", "Overworld"), "Could not create overworld.");
        Require(manager.CreateWorld("dungeon", "Dungeon"), "Could not create dungeon.");
        Require(!manager.CreateWorld("dungeon", "Duplicate"), "Duplicate world ID was accepted.");
        Require(manager.WorldCount() == 2, "World registry count is incorrect.");

        auto* overworldLifecycle = manager.GetLifecycle("overworld");
        auto* dungeonLifecycle = manager.GetLifecycle("dungeon");
        Require(overworldLifecycle && dungeonLifecycle, "Lifecycle managers are missing.");
        Require(manager.GetEventBus("overworld") && manager.GetEventBus("dungeon") &&
            manager.GetEventBus("overworld") != manager.GetEventBus("dungeon"),
            "Worlds do not own independent event buses.");
        int overworldEntityEvents = 0;
        int dungeonEntityEvents = 0;
        manager.GetEventBus("overworld")->Subscribe<EntityCreatedEvent>(
            [&overworldEntityEvents](const auto&) { ++overworldEntityEvents; });
        manager.GetEventBus("dungeon")->Subscribe<EntityCreatedEvent>(
            [&dungeonEntityEvents](const auto&) { ++dungeonEntityEvents; });
        Require(overworldLifecycle->AddInitializer([](World& world, std::string&)
        {
            const auto id = world.CreateEntity("overworld-only");
            world.AddComponent<WorldCounter>(id, WorldCounter{10});
            return true;
        }), "Overworld initializer registration failed.");
        Require(dungeonLifecycle->AddInitializer([](World& world, std::string&)
        {
            const auto id = world.CreateEntity("dungeon-only");
            world.AddComponent<WorldCounter>(id, WorldCounter{100});
            return true;
        }), "Dungeon initializer registration failed.");

        Require(manager.InitializeWorld("overworld"), "Overworld initialization failed.");
        Require(manager.InitializeWorld("dungeon"), "Dungeon initialization failed.");
        Require(manager.GetWorld("overworld") != manager.GetWorld("dungeon"),
            "Managed worlds share the same World instance.");
        Require(manager.GetWorld("overworld")->GetWorldId() != manager.GetWorld("dungeon")->GetWorldId(),
            "Managed worlds share the same runtime world identity.");
        Require(overworldEntityEvents == 1 && dungeonEntityEvents == 1,
            "Entity lifecycle events leaked between independent world event buses.");

        int overworldTicks = 0;
        int dungeonTicks = 0;
        Require(overworldLifecycle->RegisterSystem("overworld-counter", 0,
            [&overworldTicks](World& world, float delta)
            {
                ++overworldTicks;
                world.ForEach<WorldCounter>([delta](EntityId, WorldCounter& counter)
                {
                    counter.value += static_cast<int>(delta * 10.0f);
                });
            }) != 0, "Overworld system registration failed.");
        Require(dungeonLifecycle->RegisterSystem("dungeon-counter", 0,
            [&dungeonTicks](World& world, float delta)
            {
                ++dungeonTicks;
                world.ForEach<WorldCounter>([delta](EntityId, WorldCounter& counter)
                {
                    counter.value += static_cast<int>(delta * 20.0f);
                });
            }) != 0, "Dungeon system registration failed.");

        Require(manager.StartWorld("overworld"), "Could not start overworld.");
        Require(manager.StartWorld("dungeon"), "Could not start dungeon.");
        Require(manager.SetTimeScale("dungeon", 0.5f), "Could not set dungeon time scale.");
        Require(manager.TickAll(1.0f), "TickAll failed.");
        Require(overworldTicks == 1 && dungeonTicks == 1, "Not every running world was ticked exactly once.");
        Require(manager.GetWorld("overworld")->GetComponent<WorldCounter>(1)->value == 20,
            "Overworld did not receive its independent full delta time.");
        Require(manager.GetWorld("dungeon")->GetComponent<WorldCounter>(1)->value == 110,
            "Dungeon time scale was not applied independently.");

        Require(manager.SetActiveWorld("dungeon"), "Active world selection failed.");
        Require(manager.GetActiveWorld() == manager.GetWorld("dungeon"),
            "Active world accessor did not resolve the selected world.");
        Require(manager.PauseWorld("dungeon"), "Dungeon pause failed.");
        Require(manager.TickAll(1.0f), "TickAll should continue while one world is paused.");
        Require(dungeonTicks == 1 && overworldTicks == 2,
            "Paused world advanced or an independent running world stalled.");

        const auto stats = manager.Stats();
        Require(stats.totalWorlds == 2 && stats.runningWorlds == 1 &&
            stats.pausedWorlds == 1 && stats.totalEntities == 2 && stats.totalSystems == 2,
            "Multi-world diagnostics do not reflect live worlds.");
        const auto list = manager.ListWorlds();
        Require(list.size() == 2 && list[0].id == "dungeon" && list[1].id == "overworld",
            "World listing is not stable and deterministic.");

        Require(manager.DestroyWorld("dungeon"), "Dungeon destruction failed.");
        Require(!manager.ContainsWorld("dungeon") && manager.WorldCount() == 1,
            "Destroyed world remains registered.");
        Require(manager.ActiveWorldId() == "overworld" &&
            manager.GetActiveWorld() == manager.GetWorld("overworld"),
            "Active world did not fall back after destruction.");
        Require(manager.GetWorld("overworld")->GetComponent<WorldCounter>(1)->value == 30,
            "Destroying dungeon modified overworld state.");
        Require(manager.DestroyAll(), "DestroyAll failed.");
        Require(manager.WorldCount() == 0 && manager.GetActiveWorld() == nullptr,
            "DestroyAll retained worlds or active selection.");
    }

    void TestLimitsValidationAndTickControls()
    {
        MultiWorldManager manager(nullptr, 1);
        std::string error;
        Require(manager.CreateWorld("primary", "Primary"), "World creation failed.");
        Require(!manager.CreateWorld("overflow", "Overflow", &error) && !error.empty(),
            "Maximum world count was not enforced.");
        Require(manager.InitializeWorld("primary"), "World initialization failed.");
        int ticks = 0;
        auto* lifecycle = manager.GetLifecycle("primary");
        Require(lifecycle->RegisterSystem("tick-counter", 0,
            [&ticks](World&, float) { ++ticks; }) != 0, "System registration failed.");
        Require(manager.StartWorld("primary"), "World start failed.");
        Require(!manager.SetTimeScale("primary", -1.0f), "Negative time scale was accepted.");
        Require(!manager.SetTimeScale("primary", std::numeric_limits<float>::infinity()),
            "Infinite time scale was accepted.");
        Require(!manager.TickAll(-0.1f), "Negative delta time was accepted.");
        Require(manager.SetTickingEnabled("primary", false), "Tick disable failed.");
        Require(manager.TickAll(0.1f) && ticks == 0, "Disabled world continued ticking.");
        Require(manager.SetTickingEnabled("primary", true), "Tick enable failed.");
        Require(manager.SetTimeScale("primary", 0.0f), "Zero time scale should be valid.");
        Require(manager.TickAll(0.1f) && ticks == 1, "Zero time scale should tick with zero delta.");
        Require(manager.StopWorld("primary"), "World stop failed.");
        const auto previousWorldIdentity = manager.GetWorld("primary")->GetWorldId();
        Require(manager.ResetWorld("primary"), "Stopped world reset failed.");
        Require(manager.GetLifecycle("primary")->State() == WorldLifecycleState::Ready,
            "Reset world did not return to Ready state.");
        Require(manager.GetWorld("primary")->GetWorldId() != previousWorldIdentity,
            "Reset world reused the previous runtime identity.");
        Require(manager.StartWorld("primary"), "Reset world could not be restarted.");
        Require(manager.StopWorld("primary"), "Reset world could not be stopped.");
        Require(manager.DestroyAll(), "Final world cleanup failed.");
    }
}

int main()
{
    try
    {
        TestIndependentWorldExecutionAndIsolation();
        std::cout << "PASS independent worlds, ECS isolation, per-world scheduling and lifecycle\n";
        TestLimitsValidationAndTickControls();
        std::cout << "PASS world limits, time scale, tick controls and input validation\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL multi-world management: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
