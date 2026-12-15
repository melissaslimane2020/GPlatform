#include "GPlatform/Scene/WorldStreamingSystem.hpp"

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
    using namespace GPlatform::Scene;
    struct RegionMarker { int value = 0; };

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
}

int main()
{
    try
    {
        TestAsyncLoadSaveAndUnload();
        std::cout << "PASS asynchronous region load, ECS commit, persistence and unload\n";
        TestSaveFailureRetainsLiveEntities();
        std::cout << "PASS failed region persistence retains live ECS entities\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL world streaming: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
