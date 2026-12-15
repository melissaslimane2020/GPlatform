#include "GPlatform/Scene/WorldStreamingSystem.hpp"
#include "GPlatform/Scene/WorldPartitioningSystem.hpp"

#include <limits>
#include <memory>

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
    using namespace GPlatform::Scene;
    struct RegionMarker { int value = 0; };
    struct NonCopyableMarker { std::unique_ptr<int> value; };

    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    void TestAsyncLoadSaveAndUnload()
    {
        int saves = 0;
        WorldStreamingConfig config;
        config.regionSize = 100.0f;
        config.loadRadius = 0;
        config.unloadRadius = 0;
        config.maxConcurrentLoads = 1;
        config.maxLoadsPerUpdate = 1;

        WorldStreamingSystem streaming(
            [](WorldRegionKey key, World& payload, std::string&)
            {
                if (key == WorldRegionKey{0, 0})
                {
                    const auto id = payload.CreateEntity("streamed-region-entity");
                    TransformComponent transform;
                    transform.position[0] = 10.0f;
                    transform.position[2] = 15.0f;
                    payload.AddComponent<TransformComponent>(id, transform);
                    payload.AddComponent<RegionMarker>(id, RegionMarker{42});
                }
                return true;
            },
            [&saves](WorldRegionKey, const World& snapshot, std::string&)
            {
                ++saves;
                return snapshot.EntityCount() == 1 &&
                    snapshot.GetComponent<RegionMarker>(1) != nullptr;
            }, config);

        World world;
        const float origin[3]{0.0f, 0.0f, 0.0f};
        Require(streaming.Update(world, origin), "Initial streaming update failed.");
        streaming.WaitForIo();
        Require(streaming.Update(world, origin), "Load completion update failed.");
        Require(streaming.IsResident({0, 0}), "Region did not become resident.");
        Require(world.EntityCount() == 1, "Loaded region entities were not committed to the live ECS world.");
        Require(world.GetComponent<RegionMarker>(1)->value == 42, "Loaded component data was not preserved.");

        const float distant[3]{1000.0f, 0.0f, 1000.0f};
        Require(streaming.Update(world, distant), "Distant streaming update failed.");
        streaming.WaitForIo();
        Require(streaming.Update(world, distant), "Save completion update failed.");
        Require(!streaming.IsResident({0, 0}), "Distant region was not unloaded.");
        Require(world.FindEntity(1) == nullptr, "Unloaded region entities remain in the live ECS world.");
        Require(saves == 1, "Region persistence provider was not invoked exactly once.");
        Require(streaming.Stats().saveFailures == 0, "Unexpected region persistence failure.");
    }

    void TestSaveFailureRetainsLiveEntities()
    {
        WorldStreamingConfig config;
        config.regionSize = 64.0f;
        config.loadRadius = 0;
        config.unloadRadius = 0;
        WorldStreamingSystem streaming(
            [](WorldRegionKey, World& payload, std::string&)
            {
                const auto id = payload.CreateEntity("must-survive-failed-save");
                TransformComponent transform;
                payload.AddComponent<TransformComponent>(id, transform);
                return true;
            },
            [](WorldRegionKey, const World&, std::string&) { return false; }, config);

        World world;
        const float origin[3]{0.0f, 0.0f, 0.0f};
        Require(streaming.Update(world, origin), "Initial update failed.");
        streaming.WaitForIo();
        Require(streaming.Update(world, origin), "Load completion failed.");
        const float distant[3]{640.0f, 0.0f, 640.0f};
        Require(streaming.Update(world, distant), "Unload request failed.");
        streaming.WaitForIo();
        Require(streaming.Update(world, distant), "Failed-save completion update failed.");
        Require(world.FindEntity(1) != nullptr, "Failed persistence incorrectly removed live entities.");
        Require(streaming.Stats().saveFailures == 1, "Save failure was not counted.");
    }

    void TestFailedComponentCopyRollsBackEveryEntity()
    {
        WorldStreamingConfig config;
        config.regionSize = 100.0f;
        config.loadRadius = 0;
        config.unloadRadius = 0;
        config.maxConcurrentLoads = 1;
        config.maxLoadsPerUpdate = 1;

        WorldStreamingSystem streaming(
            [](WorldRegionKey, World& payload, std::string&)
            {
                const EntityId first = payload.CreateEntity("copyable-before-failure");
                TransformComponent transform;
                payload.AddComponent<TransformComponent>(first, transform);

                const EntityId second = payload.CreateEntity("non-copyable-component");
                payload.AddComponent<NonCopyableMarker>(
                    second, NonCopyableMarker{std::make_unique<int>(7)});
                return true;
            },
            [](WorldRegionKey, const World&, std::string&) { return true; },
            config);

        World world;
        const float origin[3]{0.0f, 0.0f, 0.0f};
        Require(streaming.Update(world, origin), "Initial transactional load request failed.");
        streaming.WaitForIo();
        Require(!streaming.Update(world, origin),
            "A region containing a non-copyable component was incorrectly committed.");
        Require(world.EntityCount() == 0,
            "Failed region commit left partially restored entities in the live world.");
        Require(!streaming.IsResident({0, 0}),
            "A region with a failed component copy was marked resident.");
        Require(streaming.Stats().loadFailures == 1,
            "Transactional region load failure was not counted exactly once.");
    }

    void TestWorldPartitioningAndSpatialQueries()
    {
        WorldPartitionConfig config;
        config.regionSize = 100.0;
        WorldPartitioningSystem partitioning(config);
        World world;

        const EntityId west = world.CreateEntity("west-boundary");
        TransformComponent westTransform;
        westTransform.position[0] = -0.01f;
        westTransform.position[2] = 0.0f;
        world.AddComponent<TransformComponent>(west, westTransform);

        const EntityId northEast = world.CreateEntity("north-east");
        TransformComponent northEastTransform;
        northEastTransform.position[0] = 100.0f;
        northEastTransform.position[2] = 100.0f;
        world.AddComponent<TransformComponent>(northEast, northEastTransform);

        (void)world.CreateEntity("non-spatial-entity");
        std::string error;
        Require(partitioning.Synchronize(world, &error), "Initial world partition synchronization failed.");
        Require(partitioning.Validate(world, &error), "Initial partition index invariants failed.");

        WorldRegionKey key;
        Require(partitioning.FindRegion(west, key) && key == WorldRegionKey{-1, 0},
            "Negative world coordinates were not assigned using floor semantics.");
        Require(partitioning.FindRegion(northEast, key) && key == WorldRegionKey{1, 1},
            "Exact positive region boundaries were not assigned to the next region.");

        const auto initialStats = partitioning.Stats();
        Require(initialStats.regions == 2 && initialStats.assignedEntities == 2 &&
            initialStats.unassignedEntities == 1,
            "Partition statistics do not reflect actual ECS membership.");

        const auto nearby = partitioning.QueryEntities(world, {-10.0, -10.0, 10.0, 10.0});
        Require(nearby.size() == 1 && nearby.front().id == west,
            "Exact spatial query returned incorrect entities.");
        Require(partitioning.GetRegionEntities({-1, 0}).size() == 1,
            "Region membership lookup returned incorrect entity count.");
        Require(partitioning.GetNeighbors({0, 0}, false).size() == 4 &&
            partitioning.GetNeighbors({0, 0}, true).size() == 8,
            "Cardinal/diagonal neighbor enumeration is incorrect.");

        auto* movedTransform = world.GetComponent<TransformComponent>(west);
        Require(movedTransform != nullptr, "Expected transform component was not found.");
        movedTransform->position[0] = 101.0f;
        movedTransform->position[2] = 101.0f;
        Require(!partitioning.Validate(world, &error),
            "Partition validator did not detect an entity moved before index synchronization.");
        Require(partitioning.Synchronize(world, &error), "Partition migration synchronization failed.");
        Require(partitioning.FindRegion(west, key) && key == WorldRegionKey{1, 1},
            "Entity movement did not migrate its spatial partition membership.");
        Require(partitioning.Stats().migrationCount == 1,
            "Partition migration was not recorded exactly once.");
        Require(partitioning.Validate(world, &error), "Partition invariants failed after migration.");

        Require(world.DestroyEntity(northEast), "Test entity destruction failed.");
        Require(partitioning.Synchronize(world, &error), "Partition removal synchronization failed.");
        Require(!partitioning.FindRegion(northEast, key),
            "Destroyed entity remained in the partition index.");
        Require(partitioning.Stats().removalCount == 1,
            "Destroyed entity removal was not recorded.");

        WorldPartitionAabb bounds;
        Require(partitioning.GetRegionBounds({1, 1}, bounds) &&
            bounds.minX == 100.0 && bounds.minZ == 100.0 &&
            bounds.maxX == 200.0 && bounds.maxZ == 200.0,
            "Partition world-space bounds are incorrect.");

        WorldRegionKey invalid;
        Require(!partitioning.ToRegion(std::numeric_limits<double>::quiet_NaN(), 0.0, invalid),
            "Non-finite coordinates must be rejected.");
        World scheduledWorld;
        const EntityId scheduledEntity = scheduledWorld.CreateEntity("scheduled-partition-entity");
        TransformComponent scheduledTransform;
        scheduledTransform.position[0] = -125.0f;
        scheduledWorld.AddComponent<TransformComponent>(scheduledEntity, scheduledTransform);
        SystemScheduler scheduler;
        WorldPartitioningSystem scheduledPartitioning(config);
        const auto registration = scheduledPartitioning.RegisterWith(scheduler);
        (void)registration;
        scheduler.Update(scheduledWorld, 1.0f / 60.0f);
        Require(scheduledPartitioning.FindRegion(scheduledEntity, key) && key == WorldRegionKey{-2, 0},
            "Scheduler registration did not synchronize live ECS entities into partitions.");

        World otherWorld;
        Require(!partitioning.Synchronize(otherWorld, &error),
            "A partition index must reject a different World instance.");
        partitioning.Reset();
        Require(partitioning.Synchronize(otherWorld, &error),
            "Reset did not allow the partition index to bind to a replacement World.");
    }

    void TestWorldPartitioningRejectsInvalidConfiguration()
    {
        bool rejected = false;
        try
        {
            WorldPartitionConfig config;
            config.regionSize = 0.0;
            WorldPartitioningSystem invalid(config);
            (void)invalid;
        }
        catch (const std::invalid_argument&)
        {
            rejected = true;
        }
        Require(rejected, "World partitioning accepted a zero-sized region.");
    }
}

int main()
{
    try
    {
        TestAsyncLoadSaveAndUnload();
        std::cout << "PASS asynchronous region load, ECS commit, persistence and unload\n";
        TestSaveFailureRetainsLiveEntities();
        std::cout << "PASS failed region persistence retains live ECS entities\n";
        TestFailedComponentCopyRollsBackEveryEntity();
        std::cout << "PASS failed component copy rolls back the entire streamed region\n";
        TestWorldPartitioningAndSpatialQueries();
        std::cout << "PASS world partition assignment, migration, spatial queries and invariants\\n";
        TestWorldPartitioningRejectsInvalidConfiguration();
        std::cout << "PASS world partition configuration validation\\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL world streaming: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
