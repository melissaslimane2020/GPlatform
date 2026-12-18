#include "GPlatform/Scene/SceneRuntimeSynchronization.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace GPlatform::Scene;

int main()
{
    // World identity is part of the consumer version contract even when a
    // caller accidentally reuses the same scene generation for another World.
    World previousWorld;
    World replacementWorld;
    const auto identityRecovery = SceneRuntimeSyncRecovery::Prepare(
        replacementWorld, 0, true, 12, 12, previousWorld.GetWorldId());
    if (!identityRecovery.fullResynchronization ||
        identityRecovery.reason != SceneRuntimeSyncRecoveryReason::WorldIdentityChanged)
        return 16;
    SceneManager scenes;
    Scene& firstScene = scenes.NewScene(L"Runtime Sync Test");
    SystemScheduler scheduler;
    SceneRuntimeSynchronization synchronization;

    std::vector<SceneRuntimeSyncContext> received;
    int retryAttempts = 0;
    int retryDeliveries = 0;
    int snapshotCaptures = 0;
    bool consumersShareSnapshot = false;

    synchronization.SetSnapshotProvider(
        [&snapshotCaptures](const World& world) -> SceneRuntimeSyncSnapshot::Payload
        {
            ++snapshotCaptures;
            return std::make_shared<const std::vector<Entity>>(world.GetEntities());
        });

    (void)synchronization.RegisterConsumer("test-recorder",
        [&received](const World&, const SceneRuntimeSyncContext& context)
        {
            received.push_back(context);
        });
    (void)synchronization.RegisterConsumer("retry-consumer",
        [&retryAttempts, &retryDeliveries, &received, &consumersShareSnapshot]
        (const World&, const SceneRuntimeSyncContext& context)
        {
            if (context.fullResynchronization && !received.empty())
                consumersShareSnapshot = context.snapshot == received.back().snapshot;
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
    if (!received.back().snapshot ||
        received.back().snapshot->SceneId() != firstScene.id ||
        received.back().snapshot->SceneGeneration() != scenes.GetGeneration() ||
        received.back().snapshot->WorldId() != firstScene.world.GetWorldId() ||
        received.back().snapshot->JournalCursor() != received.back().changes.nextCursor ||
        !received.back().snapshot->PayloadAs<std::vector<Entity>>() ||
        snapshotCaptures != 1 || !consumersShareSnapshot)
        return 3;

    const EntityId entity = firstScene.world.CreateEntity("runtime-change");
    auto& transform = firstScene.world.AddComponent<TransformComponent>(entity);
    transform.position[0] = 3.0f;
    firstScene.world.MarkComponentChanged<TransformComponent>(entity);
    scheduler.Update(firstScene.world, 1.0f / 60.0f);
    if (received.size() != 2 || received.back().fullResynchronization ||
        received.back().snapshot ||
        received.back().changes.changes.empty() ||
        std::none_of(received.back().changes.changes.begin(), received.back().changes.changes.end(),
            [](const WorldChangeRecord& change)
            {
                return change.kind == WorldChangeKind::ComponentUpdated &&
                    change.component == std::type_index(typeid(TransformComponent));
            }))
        return 4;
    if (retryAttempts != 1 || retryDeliveries != 1) return 5;

    // A failed consumer keeps its own cursor and receives the unacknowledged
    // journal batch again; the other consumer has already advanced independently.
    scheduler.Update(firstScene.world, 1.0f / 60.0f);
    if (received.size() != 2 || retryAttempts != 2 || retryDeliveries != 2) return 6;

    Scene& secondScene = scenes.NewScene(L"Replacement Scene");
    scheduler.Update(secondScene.world, 1.0f / 60.0f);
    if (received.size() != 3 || !received.back().fullResynchronization ||
        received.back().recoveryReason != SceneRuntimeSyncRecoveryReason::SceneGenerationChanged ||
        !received.back().snapshot ||
        received.back().sceneId != secondScene.id ||
        received.back().sceneGeneration != scenes.GetGeneration() ||
        snapshotCaptures != 2)
        return 7;

    const auto stats = synchronization.Stats();
    if (stats.frames != 4 || stats.fullResynchronizations != 4 ||
        stats.consumerFailures != 1 || stats.consumerRetries != 1 ||
        stats.snapshotFailures != 0 || stats.consumers != 2)
        return 8;

    const auto diagnostics = synchronization.Diagnostics();
    if (diagnostics.consumers.size() != 2 ||
        diagnostics.consumers[1].name != "retry-consumer" ||
        diagnostics.consumers[1].retryCount != 1 ||
        !diagnostics.consumers[1].healthy ||
        diagnostics.consumers[1].lastFailure.empty() ||
        diagnostics.worldId != secondScene.world.GetWorldId())
        return 9;

    if (!synchronization.UnregisterFrom(scheduler)) return 10;

    // A failed snapshot capture must not acknowledge the generation. The next
    // frame retries the full snapshot and only then advances the consumer cursor.
    SceneManager recoveryScenes;
    Scene& recoveryScene = recoveryScenes.NewScene(L"Snapshot Recovery");
    SystemScheduler recoveryScheduler;
    SceneRuntimeSynchronization recovery;
    int providerAttempts = 0;
    int recoveredDeliveries = 0;
    recovery.SetSnapshotProvider([&providerAttempts](const World& world)
        -> SceneRuntimeSyncSnapshot::Payload
    {
        if (providerAttempts++ == 0)
            throw std::runtime_error("intentional snapshot failure");
        return std::make_shared<const std::vector<Entity>>(world.GetEntities());
    });
    (void)recovery.RegisterConsumer("snapshot-recovery",
        [&recoveredDeliveries](const World&, const SceneRuntimeSyncContext& context)
        {
            if (context.fullResynchronization && context.snapshot) ++recoveredDeliveries;
        });
    (void)recovery.RegisterWith(recoveryScheduler, recoveryScenes);
    recoveryScheduler.Update(recoveryScene.world, 1.0f / 60.0f);
    if (recoveredDeliveries != 0 || recovery.Stats().snapshotFailures != 1) return 11;
    recoveryScheduler.Update(recoveryScene.world, 1.0f / 60.0f);
    if (recoveredDeliveries != 1 || recovery.Stats().consumerRetries != 1) return 12;
    if (!recovery.UnregisterFrom(recoveryScheduler)) return 13;

    // With no consumers the coordinator owns and can release the whole journal.
    // A later consumer is initialized by a full snapshot, not stale journal rows.
    SceneManager emptyScenes;
    Scene& emptyScene = emptyScenes.NewScene(L"Empty Consumer Set");
    SystemScheduler emptyScheduler;
    SceneRuntimeSynchronization empty;
    (void)empty.RegisterWith(emptyScheduler, emptyScenes);
    (void)emptyScene.world.CreateEntity("unobserved");
    emptyScheduler.Update(emptyScene.world, 1.0f / 60.0f);
    if (emptyScene.world.ReadChangesSince(0).complete) return 14;
    if (!empty.UnregisterFrom(emptyScheduler)) return 15;

    // Slow-consumer policy is a soft budget: measure and report every overrun,
    // but preserve synchronous ordered delivery and never drop the journal batch.
    SceneManager slowScenes;
    Scene& slowScene = slowScenes.NewScene(L"Slow Consumer Policy");
    SystemScheduler slowScheduler;
    SceneRuntimeSynchronization slow;
    slow.SetSlowConsumerBudget(std::chrono::milliseconds(1));
    int slowDeliveries = 0;
    (void)slow.RegisterConsumer("slow-consumer",
        [&slowDeliveries](const World&, const SceneRuntimeSyncContext&)
        {
            ++slowDeliveries;
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        });
    (void)slow.RegisterWith(slowScheduler, slowScenes);
    slowScheduler.Update(slowScene.world, 1.0f / 60.0f);
    const auto slowDiagnostics = slow.Diagnostics();
    if (slowDeliveries != 1 || slow.Stats().slowConsumerCalls != 1 ||
        slowDiagnostics.consumers.size() != 1 ||
        !slowDiagnostics.consumers[0].exceededBudgetLastCall ||
        slowDiagnostics.consumers[0].slowCallCount != 1 ||
        slowDiagnostics.consumers[0].lastSlowFrame != slowDiagnostics.frame ||
        slowDiagnostics.consumers[0].lastDurationNanoseconds < 1'000'000 ||
        slowDiagnostics.consumers[0].maxDurationNanoseconds < 1'000'000)
        return 17;
    (void)slowScene.world.CreateEntity("slow-consumer-follow-up");
    slowScheduler.Update(slowScene.world, 1.0f / 60.0f);
    const auto slowStats = slow.Stats();
    if (slowDeliveries != 2 || slowStats.slowConsumerCalls != 2 ||
        slowStats.totalConsumerDurationNanoseconds < 2'000'000 ||
        slowStats.maxConsumerDurationNanoseconds < 1'000'000 ||
        slow.Diagnostics().consumers[0].lastDurationNanoseconds < 1'000'000)
        return 18;
    if (!slow.UnregisterFrom(slowScheduler)) return 19;

    std::cout << "Scene runtime synchronization tests passed.\n";
    return 0;
}
