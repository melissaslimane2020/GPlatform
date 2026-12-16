#include "GPlatform/Scene/MultiWorldManager.hpp"
#include "GPlatform/Scene/WorldTimeManagement.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>

namespace
{
    using namespace GPlatform::Scene;
    struct WorldCounter { int value = 0; };
    struct IsolationProbe { int value = 0; };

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

        Require(manager.RegisterWorldResource("overworld", "shared-name",
            std::make_shared<IsolationProbe>(IsolationProbe{11})),
            "Overworld could not register a world-local resource.");
        Require(manager.RegisterWorldResource("dungeon", "shared-name",
            std::make_shared<IsolationProbe>(IsolationProbe{99})),
            "Dungeon could not register the same resource key in its isolated partition.");
        auto overworldLease = manager.AcquireWorldResource<IsolationProbe>("overworld", "shared-name");
        auto dungeonLease = manager.AcquireWorldResource<IsolationProbe>("dungeon", "shared-name");
        Require(!manager.RuntimeIsolation().RegisterResource(
            manager.GetWorld("overworld")->GetWorldId(), *manager.GetWorld("dungeon"),
            "cross-world-forbidden", std::make_shared<IsolationProbe>()),
            "A world registered a resource through another world's partition.");
        Require(overworldLease && dungeonLease && overworldLease->value == 11 &&
            dungeonLease->value == 99,
            "Identical resource keys resolved across world isolation boundaries.");

        int overworldTicks = 0;
        int dungeonTicks = 0;
        Require(overworldLifecycle->RegisterSystem("overworld-counter", 0,
            [&overworldTicks, &manager](World& world, float delta)
            {
                ++overworldTicks;
                Require(WorldRuntimeIsolation::IsWorldExecutionActive(world.GetWorldId()),
                    "Overworld system did not execute inside its runtime isolation scope.");
                Require(!manager.AcquireWorldResource<IsolationProbe>("dungeon", "shared-name"),
                    "Overworld system accessed a resource owned by dungeon.");
                Require(!manager.RegisterWorldResource("dungeon", "intrusion",
                    std::make_shared<IsolationProbe>()),
                    "Overworld system registered a resource in dungeon.");
                world.ForEach<WorldCounter>([delta](EntityId, WorldCounter& counter)
                {
                    counter.value += static_cast<int>(delta * 10.0f);
                });
            }) != 0, "Overworld system registration failed.");
        Require(dungeonLifecycle->RegisterSystem("dungeon-counter", 0,
            [&dungeonTicks](World& world, float delta)
            {
                ++dungeonTicks;
                Require(WorldRuntimeIsolation::IsWorldExecutionActive(world.GetWorldId()),
                    "Dungeon system did not execute inside its runtime isolation scope.");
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
        Require(WorldRuntimeIsolation::CurrentWorldId() == 0,
            "World execution context leaked after TickAll returned.");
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

        const auto survivingWorldId = manager.GetWorld("overworld")->GetWorldId();
        Require(manager.DestroyWorld("dungeon"), "Dungeon destruction failed.");
        Require(manager.RuntimeIsolation().IsRegistered(survivingWorldId) &&
            manager.RuntimeIsolation().PartitionCount() == 1,
            "Destroying dungeon did not preserve only the surviving world's partition.");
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

    void TestFailureIsolationAcrossWorlds()
    {
        MultiWorldManager manager;
        Require(manager.CreateWorld("a-faulty", "Faulty"), "Faulty world creation failed.");
        Require(manager.CreateWorld("z-healthy", "Healthy"), "Healthy world creation failed.");
        Require(manager.InitializeWorld("a-faulty") && manager.InitializeWorld("z-healthy"),
            "Failure-isolation world initialization failed.");

        int healthyTicks = 0;
        Require(manager.GetLifecycle("a-faulty")->RegisterSystem("throwing-system", 0,
            [](World& world, float) {
                Require(WorldRuntimeIsolation::IsWorldExecutionActive(world.GetWorldId()),
                    "Faulty world did not execute inside its own isolation scope.");
                throw std::runtime_error("intentional isolated failure");
            }) != 0,
            "Throwing system registration failed.");
        Require(manager.GetLifecycle("z-healthy")->RegisterSystem("healthy-system", 0,
            [&healthyTicks](World& world, float) {
                Require(WorldRuntimeIsolation::IsWorldExecutionActive(world.GetWorldId()),
                    "Healthy world did not execute inside its own isolation scope.");
                ++healthyTicks;
            }) != 0,
            "Healthy system registration failed.");
        Require(manager.StartWorld("a-faulty") && manager.StartWorld("z-healthy"),
            "Failure-isolation worlds could not start.");

        std::string error;
        Require(!manager.TickAll(1.0f / 60.0f, &error) && !error.empty(),
            "TickAll did not report a failed world's execution.");
        Require(WorldRuntimeIsolation::CurrentWorldId() == 0,
            "A failed world leaked its runtime execution scope.");
        Require(manager.GetLifecycle("a-faulty")->State() == WorldLifecycleState::Failed,
            "Faulty world did not enter Failed state.");
        Require(manager.GetLifecycle("z-healthy")->State() == WorldLifecycleState::Running &&
            healthyTicks == 1,
            "A failed world prevented an independent healthy world from ticking.");
        Require(manager.Stats().failedWorlds == 1 && manager.Stats().runningWorlds == 1,
            "Failure diagnostics do not distinguish failed and running worlds.");
        Require(manager.DestroyAll(), "Failure-isolation cleanup failed.");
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
        Require(!manager.RuntimeIsolation().IsRegistered(previousWorldIdentity) &&
            manager.RuntimeIsolation().IsRegistered(manager.GetWorld("primary")->GetWorldId()),
            "Reset did not replace the old runtime isolation partition.");
        Require(manager.GetWorld("primary")->GetWorldId() != previousWorldIdentity,
            "Reset world reused the previous runtime identity.");
        Require(manager.StartWorld("primary"), "Reset world could not be restarted.");
        Require(manager.StopWorld("primary"), "Reset world could not be stopped.");
        Require(manager.DestroyAll(), "Final world cleanup failed.");
    }

    void TestIndependentWorldTimeManagement()
    {
        MultiWorldManager worlds;
        Require(worlds.CreateWorld("clock-a", "Clock A") &&
            worlds.CreateWorld("clock-b", "Clock B"), "Clock worlds could not be created.");
        Require(worlds.InitializeWorld("clock-a") && worlds.InitializeWorld("clock-b"),
            "Clock worlds could not be initialized.");

        int ticksA = 0;
        int ticksB = 0;
        double receivedDeltaA = 0.0;
        double receivedDeltaB = 0.0;
        Require(worlds.GetLifecycle("clock-a")->RegisterSystem("clock-a-counter", 0,
            [&ticksA, &receivedDeltaA](World&, float delta)
            { ++ticksA; receivedDeltaA += delta; }) != 0, "Clock A system registration failed.");
        Require(worlds.GetLifecycle("clock-b")->RegisterSystem("clock-b-counter", 0,
            [&ticksB, &receivedDeltaB](World&, float delta)
            { ++ticksB; receivedDeltaB += delta; }) != 0, "Clock B system registration failed.");
        Require(worlds.StartWorld("clock-a") && worlds.StartWorld("clock-b"),
            "Clock worlds could not start.");

        WorldTimeManagement time(worlds);
        const WorldTimeConfig config{0.01, 0.05, 3};
        Require(time.AttachWorld("clock-a", config) && time.AttachWorld("clock-b", config),
            "Per-world clocks could not be attached.");
        Require(time.SetTimeScale("clock-b", 2.0), "Clock B time scale could not be changed.");

        WorldTimeAdvanceResult frameA{};
        WorldTimeAdvanceResult frameB{};
        Require(time.AdvanceWorld("clock-a", 0.025, &frameA), "Clock A advance failed.");
        Require(time.AdvanceWorld("clock-b", 0.025, &frameB), "Clock B advance failed.");
        Require(frameA.fixedSteps == 2 && frameB.fixedSteps == 3,
            "Independent fixed-step accumulators or time scaling are incorrect.");
        Require(ticksA == 2 && ticksB == 3,
            "ECS systems did not receive the expected fixed simulation ticks.");
        Require(std::abs(receivedDeltaA - 0.02) < 0.0001 &&
            std::abs(receivedDeltaB - 0.03) < 0.0001,
            "World systems received incorrect fixed delta values.");

        Require(time.SetPaused("clock-b", true), "Clock B pause failed.");
        Require(time.AdvanceWorld("clock-b", 0.04, &frameB) &&
            frameB.fixedSteps == 0 && ticksB == 3, "Paused world time advanced.");
        Require(time.SetPaused("clock-b", false), "Clock B resume failed.");

        Require(time.AdvanceWorld("clock-a", 0.20, &frameA),
            "Clock A bounded catch-up advance failed.");
        Require(frameA.fixedSteps == 3 && frameA.droppedSeconds > 0.0,
            "Catch-up limit did not bound simulation work or report discarded time.");

        WorldTimeSnapshot snapshotA{};
        WorldTimeSnapshot snapshotB{};
        Require(time.GetSnapshot("clock-a", snapshotA) &&
            time.GetSnapshot("clock-b", snapshotB), "World time snapshots are unavailable.");
        Require(snapshotA.simulationTicks == static_cast<std::uint64_t>(ticksA) &&
            snapshotB.simulationTicks == static_cast<std::uint64_t>(ticksB),
            "Clock tick counters do not match actual ECS execution.");
        Require(snapshotA.elapsedSeconds > 0.0 && snapshotB.elapsedSeconds > 0.0,
            "World-local elapsed simulation time was not accumulated.");
        Require(!time.SetTimeScale("clock-a", -1.0), "Negative world time scale was accepted.");
        Require(!time.AttachWorld("clock-a", config), "Duplicate world clock attachment was accepted.");
        Require(time.ResetClock("clock-a"), "World clock reset failed.");
        Require(time.GetSnapshot("clock-a", snapshotA) && snapshotA.simulationTicks == 0 &&
            snapshotA.elapsedSeconds == 0.0, "World clock reset did not clear simulation history.");

        Require(time.DetachWorld("clock-a") && time.DetachWorld("clock-b"),
            "World clocks could not be detached.");
        Require(worlds.DestroyAll(), "Clock world cleanup failed.");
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
        TestIndependentWorldTimeManagement();
        std::cout << "PASS independent world clocks, fixed-step simulation, pause, scaling and bounded catch-up\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL multi-world management: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
