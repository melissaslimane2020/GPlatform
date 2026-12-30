#include "GPlatform/Scene/SceneManager.hpp"
#include "GPlatform/Scene/SystemScheduler.hpp"
#include "GPlatform/Input/InputSystem.hpp"
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace
{
    void Require(bool condition)
    {
        if (!condition) std::abort();
    }
}

int main()
{
    using namespace GPlatform::Scene;

    constexpr std::size_t entitiesPerScene = 1200;
    constexpr std::size_t instanceCount = 8;
    constexpr int framesPerScene = 30;

    SceneManager manager;
    Scene& source = manager.NewScene(L"Stress source");
    for (std::size_t i = 0; i < entitiesPerScene; ++i)
        (void)source.world.CreateEntity("StressEntity_" + std::to_string(i));

    Require(source.world.EntityCount() == entitiesPerScene);

    std::vector<std::string> instances;
    instances.reserve(instanceCount);
    for (std::size_t i = 0; i < instanceCount; ++i)
    {
        std::string instanceId;
        std::string error;
        Require(manager.InstantiateSceneCopy(source, instanceId, &error));
        Require(!instanceId.empty());
        const Scene* instance = manager.GetSceneInstance(instanceId);
        Require(instance != nullptr);
        Require(instance->world.EntityCount() == entitiesPerScene);
        instances.push_back(std::move(instanceId));
    }

    // Mutations in one instance must not leak into the source or sibling scenes.
    Scene* first = manager.GetSceneInstance(instances.front());
    Require(first != nullptr);
    const auto added = first->world.CreateEntity("InstanceOnlyEntity");
    Require(first->world.FindEntity(added) != nullptr);
    Require(first->world.EntityCount() == entitiesPerScene + 1);
    Require(source.world.EntityCount() == entitiesPerScene);
    for (std::size_t i = 1; i < instances.size(); ++i)
    {
        const Scene* sibling = manager.GetSceneInstance(instances[i]);
        Require(sibling != nullptr);
        Require(sibling->world.EntityCount() == entitiesPerScene);
    }

    GPlatform::Input::InputSystem input;
    std::vector<SystemScheduler> schedulers(instanceCount);
    for (std::size_t i = 0; i < instanceCount; ++i)
    {
        Require(schedulers[i].RegisterSystem("SceneStressUpdate", 0,
            [](World& world, float) {
                // Touch the live world so the scheduler path is exercised on real scene data.
                (void)world.EntityCount();
            }));
        manager.AttachSceneScheduler(instances[i], schedulers[i]);
    }

    for (int frame = 0; frame < framesPerScene; ++frame)
    {
        for (std::size_t i = 0; i < instanceCount; ++i)
        {
            Scene* scene = manager.GetSceneInstance(instances[i]);
            Require(scene != nullptr);
            schedulers[i].Update(scene->world, 1.0f / 60.0f, input);
            manager.RecordSceneFrame(*scene, 16.0 + static_cast<double>(i) * 0.1);
        }
    }

    for (const auto& id : instances)
    {
        const auto profile = manager.GetSceneProfiler().Snapshot(id);
        Require(profile.history.size() == framesPerScene);
        Require(profile.latest.entityCount >= entitiesPerScene);
        Require(profile.phaseLastMilliseconds.count("SceneStressUpdate") == 1);
        Require(profile.latest.framesPerSecond > 0.0);
    }

    // Repeated teardown validates instance ownership and profiler cleanup behavior.
    for (std::size_t i = 0; i < instances.size(); i += 2)
    {
        Require(manager.DestroySceneInstance(instances[i]));
        Require(manager.GetSceneInstance(instances[i]) == nullptr);
        Require(manager.GetSceneProfiler().Snapshot(instances[i]).history.empty());
    }
    for (std::size_t i = 1; i < instances.size(); i += 2)
        Require(manager.GetSceneInstance(instances[i]) != nullptr);

    return EXIT_SUCCESS;
}
