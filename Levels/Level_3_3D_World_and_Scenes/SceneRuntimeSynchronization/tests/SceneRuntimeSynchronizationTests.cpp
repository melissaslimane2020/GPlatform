#include "GPlatform/Scene/SceneRuntimeSynchronization.hpp"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace GPlatform::Scene;

int main()
{
    SceneManager scenes;
    Scene& firstScene = scenes.NewScene(L"Runtime Sync Test");
    SystemScheduler scheduler;
    SceneRuntimeSynchronization synchronization;

    std::vector<SceneRuntimeSyncContext> received;
    int retryAttempts = 0;
    int retryDeliveries = 0;

    (void)synchronization.RegisterConsumer("test-recorder",
        [&received](const World&, const SceneRuntimeSyncContext& context)
        {
            received.push_back(context);
        });
    (void)synchronization.RegisterConsumer("retry-consumer",
        [&retryAttempts, &retryDeliveries](const World&, const SceneRuntimeSyncContext& context)
        {
            if (!context.fullResynchronization && retryAttempts++ == 0)
                throw std::runtime_error("intentional consumer failure");
            ++retryDeliveries;
        });

    const auto token = synchronization.RegisterWith(scheduler, scenes);
    if (token == 0) return 1;

    scheduler.Update(firstScene.world, 1.0f / 60.0f);
    if (received.size() != 1 || !received.back().fullResynchronization ||
        received.back().sceneGeneration != scenes.GetGeneration())
        return 2;

    const EntityId entity = firstScene.world.CreateEntity("runtime-change");
    auto& transform = firstScene.world.AddComponent<TransformComponent>(entity);
    transform.position[0] = 3.0f;
    firstScene.world.MarkComponentChanged<TransformComponent>(entity);
    scheduler.Update(firstScene.world, 1.0f / 60.0f);
    if (received.size() != 2 || received.back().fullResynchronization ||
        received.back().changes.changes.empty() ||
        std::none_of(received.back().changes.changes.begin(), received.back().changes.changes.end(),
            [](const WorldChangeRecord& change)
            {
                return change.kind == WorldChangeKind::ComponentUpdated &&
                    change.component == std::type_index(typeid(TransformComponent));
            }))
        return 3;
    if (retryAttempts != 1 || retryDeliveries != 1) return 4;

    // A failed consumer keeps its own cursor and receives the unacknowledged
    // journal batch again; the other consumer has already advanced independently.
    scheduler.Update(firstScene.world, 1.0f / 60.0f);
    if (received.size() != 2 || retryAttempts != 2 || retryDeliveries != 2) return 5;

    Scene& secondScene = scenes.NewScene(L"Replacement Scene");
    scheduler.Update(secondScene.world, 1.0f / 60.0f);
    if (received.size() != 3 || !received.back().fullResynchronization ||
        received.back().sceneId != secondScene.id ||
        received.back().sceneGeneration != scenes.GetGeneration())
        return 6;

    const auto stats = synchronization.Stats();
    if (stats.frames != 4 || stats.fullResynchronizations != 4 ||
        stats.consumerFailures != 1 || stats.consumers != 2)
        return 7;

    if (!synchronization.UnregisterFrom(scheduler)) return 8;
    std::cout << "Scene runtime synchronization tests passed.\n";
    return 0;
}
