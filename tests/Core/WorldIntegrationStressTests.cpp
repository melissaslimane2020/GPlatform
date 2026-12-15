#include "GPlatform/Scene/MultiWorldManager.hpp"
#include "GPlatform/Scene/WorldStreamingSystem.hpp"
#include "GPlatform/Scene/WorldTransitionSystem.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace
{
    using namespace GPlatform::Scene;

    struct StressCounter { std::uint64_t ticks = 0; };
    struct RegionIdentity { std::int64_t value = 0; };

    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    void TestLargeWorldsAndRepeatedSimulation()
    {
        constexpr std::size_t worldCount = 6;
        constexpr std::size_t entitiesPerWorld = 1200;
        constexpr std::size_t frames = 90;

        MultiWorldManager worlds(nullptr, worldCount);
        for (std::size_t index = 0; index < worldCount; ++index)
        {
            const auto id = "stress-world-" + std::to_string(index);
            Require(worlds.CreateWorld(id, id), "Large-world creation failed.");
            auto* lifecycle = worlds.GetLifecycle(id);
            Require(lifecycle != nullptr, "Large-world lifecycle was not registered.");
            Require(lifecycle->AddInitializer([](World& world, std::string&)
            {
                for (std::size_t entity = 0; entity < entitiesPerWorld; ++entity)
                {
                    const auto entityId = world.CreateEntity("stress-entity-" + std::to_string(entity));
                    world.AddComponent<StressCounter>(entityId, StressCounter{});
                }
                return true;
            }), "Large-world initializer registration failed.");
            Require(worlds.InitializeWorld(id), "Large-world initialization failed.");
            Require(lifecycle->RegisterSystem("stress-counter", 0,
                [](World& world, float)
                {
                    world.ForEach<StressCounter>([](EntityId, StressCounter& counter)
                    {
                        ++counter.ticks;
                    });
                }) != 0, "Large-world stress system registration failed.");
            Require(worlds.StartWorld(id), "Large-world start failed.");
        }

        for (std::size_t frame = 0; frame < frames; ++frame)
            Require(worlds.TickAll(1.0f / 60.0f), "Multi-world stress frame failed.");

        const auto stats = worlds.Stats();
        Require(stats.totalWorlds == worldCount && stats.runningWorlds == worldCount,
            "World lifecycle statistics diverged during stress simulation.");
        Require(stats.totalEntities == worldCount * entitiesPerWorld,
            "Entity totals changed during large-world simulation.");
        Require(stats.totalSystems == worldCount,
            "A world lost its registered simulation system.");

        for (std::size_t index = 0; index < worldCount; ++index)
        {
            const auto id = "stress-world-" + std::to_string(index);
            const World* world = worlds.GetWorld(id);
            Require(world && world->EntityCount() == entitiesPerWorld,
                "Large-world entity state was corrupted.");
            std::size_t checked = 0;
            world->ForEach<StressCounter>([&](EntityId, const StressCounter& counter)
            {
                Require(counter.ticks == frames, "A large-world entity missed or duplicated a simulation tick.");
                ++checked;
            });
            Require(checked == entitiesPerWorld, "Large-world component population is incomplete.");
        }
        Require(worlds.DestroyAll(), "Large-world stress cleanup failed.");
        Require(worlds.WorldCount() == 0, "Large-world cleanup retained managed worlds.");
    }

    void TestRepeatedTransitionsPreserveWorldState()
    {
        GPlatform::Core::EventBus events;
        std::size_t completedTransitions = 0;
        events.Subscribe<WorldTransitionEvent>([&](const WorldTransitionEvent& event)
        {
            if (event.phase == WorldTransitionPhase::Completed) ++completedTransitions;
        });

        MultiWorldManager worlds;
        constexpr std::size_t count = 5;
        for (std::size_t index = 0; index < count; ++index)
        {
            const auto id = "travel-world-" + std::to_string(index);
            Require(worlds.CreateWorld(id, id), "Transition world creation failed.");
            Require(worlds.InitializeWorld(id), "Transition world initialization failed.");
            const auto entity = worlds.GetWorld(id)->CreateEntity("persistent-marker");
            worlds.GetWorld(id)->AddComponent<StressCounter>(entity,
                StressCounter{static_cast<std::uint64_t>(index + 10)});
        }
        Require(worlds.StartWorld("travel-world-0"), "Initial transition world did not start.");

        WorldTransitionSystem transitions(worlds, &events);
        for (std::size_t step = 0; step < 20; ++step)
        {
            const auto targetIndex = (step + 1) % count;
            const auto target = "travel-world-" + std::to_string(targetIndex);
            const auto result = transitions.TransitionToWorld(target);
            Require(static_cast<bool>(result), "A repeated world transition failed.");
            Require(worlds.ActiveWorldId() == target, "Transition did not update the active world.");
            Require(worlds.GetLifecycle(target)->State() == WorldLifecycleState::Running,
                "The destination world is not running after transition.");
            const auto sourceIndex = step % count;
            const auto source = "travel-world-" + std::to_string(sourceIndex);
            Require(worlds.GetLifecycle(source)->State() == WorldLifecycleState::Paused,
                "The outgoing world was not paused.");
        }

        Require(completedTransitions == 20, "Transition completion events were lost or duplicated.");
        for (std::size_t index = 0; index < count; ++index)
        {
            const auto* world = worlds.GetWorld("travel-world-" + std::to_string(index));
            const auto* marker = world ? world->GetComponent<StressCounter>(1) : nullptr;
            Require(marker && marker->ticks == index + 10,
                "A world transition changed persistent in-memory entity state.");
        }
        Require(worlds.DestroyAll(), "Transition stress cleanup failed.");
    }

    void TestBoundedConcurrentRegionLoading()
    {
        constexpr std::size_t expectedRegions = 25;
        constexpr std::size_t concurrencyLimit = 4;
        std::atomic<int> activeLoads{0};
        std::atomic<int> peakLoads{0};
        std::atomic<std::size_t> completedLoads{0};

        WorldStreamingConfig config;
        config.regionSize = 64.0f;
        config.loadRadius = 2;
        config.unloadRadius = 3;
        config.maxConcurrentLoads = concurrencyLimit;
        config.maxLoadsPerUpdate = concurrencyLimit;
        config.maxResidentRegions = expectedRegions;

        WorldStreamingSystem streaming(
            [&](WorldRegionKey key, World& payload, std::string&)
            {
                const int active = activeLoads.fetch_add(1) + 1;
                int peak = peakLoads.load();
                while (active > peak && !peakLoads.compare_exchange_weak(peak, active)) {}
                std::this_thread::sleep_for(std::chrono::milliseconds(4));

                const auto stableId = static_cast<EntityId>(
                    1000000LL + (static_cast<std::int64_t>(key.x) + 100LL) * 1000LL +
                    (static_cast<std::int64_t>(key.z) + 100LL));
                const auto entity = payload.CreateEntity("streamed-stress-region", stableId);
                TransformComponent transform;
                transform.position[0] = static_cast<float>(key.x) * 64.0f + 1.0f;
                transform.position[2] = static_cast<float>(key.z) * 64.0f + 1.0f;
                payload.AddComponent<TransformComponent>(entity, transform);
                payload.AddComponent<RegionIdentity>(entity,
                    RegionIdentity{static_cast<std::int64_t>(key.x) * 100000LL + key.z});
                completedLoads.fetch_add(1);
                activeLoads.fetch_sub(1);
                return true;
            },
            [](WorldRegionKey, const World&, std::string&) { return true; },
            config);

        World world;
        const float focus[3]{0.0f, 0.0f, 0.0f};
        for (std::size_t attempt = 0; attempt < 40 &&
            streaming.Stats().residentRegions < expectedRegions; ++attempt)
        {
            Require(streaming.Update(world, focus), "Concurrent region streaming update failed.");
            streaming.WaitForIo();
            Require(streaming.Update(world, focus), "Completed region loads could not be committed.");
        }

        const auto stats = streaming.Stats();
        Require(stats.residentRegions == expectedRegions,
            "Not all requested regions became resident.");
        Require(stats.loadedEntities == expectedRegions && world.EntityCount() == expectedRegions,
            "Streamed region entities were not committed exactly once.");
        Require(stats.loadFailures == 0 && stats.loadingRegions == 0,
            "Region streaming reported failures or retained unfinished loads.");
        Require(completedLoads.load() == expectedRegions,
            "The region provider did not execute once per requested region.");
        Require(peakLoads.load() > 1,
            "The stress run did not exercise overlapping background loads.");
        Require(peakLoads.load() <= static_cast<int>(concurrencyLimit),
            "Region loading exceeded its configured concurrency limit.");

        std::size_t verified = 0;
        world.ForEach<RegionIdentity>([&](EntityId, const RegionIdentity& identity)
        {
            (void)identity;
            ++verified;
        });
        Require(verified == expectedRegions, "Streamed region component data was lost.");
    }
}

int main()
{
    try
    {
        TestLargeWorldsAndRepeatedSimulation();
        std::cout << "PASS large-world simulation: 6 worlds, 7,200 entities, 90 frames\n";
        TestRepeatedTransitionsPreserveWorldState();
        std::cout << "PASS world transition stress: 20 transitions with state preservation\n";
        TestBoundedConcurrentRegionLoading();
        std::cout << "PASS concurrent region loading: 25 regions with measured worker concurrency\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL world integration stress: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
