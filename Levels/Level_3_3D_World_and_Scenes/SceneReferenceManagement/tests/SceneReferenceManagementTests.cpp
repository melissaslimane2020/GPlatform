#include "GPlatform/Scene/SceneReferenceManager.hpp"
#include "GPlatform/Scene/SceneManager.hpp"

#include <cstdlib>
#include <string>
#include <vector>

namespace
{
    void Require(bool value)
    {
        if (!value) std::abort();
    }
}

int main()
{
    using namespace GPlatform::Scene;

    World mainWorld;
    World streamedWorld;
    const auto player = mainWorld.CreateEntity("Player");
    const auto weapon = mainWorld.CreateEntity("Weapon");
    const auto objective = streamedWorld.CreateEntity("Objective");

    SceneReferenceManager references;
    references.SetWorldResolver([&](const std::string& id) -> World* {
        if (id == "main") return &mainWorld;
        if (id == "streamed") return &streamedWorld;
        return nullptr;
    });

    std::string error;
    Require(references.Add("main", player, "streamed", objective,
        SceneReferenceStrength::Strong, "active-objective", &error));
    Require(error.empty());
    Require(references.Add("main", weapon, "streamed", objective,
        SceneReferenceStrength::Weak, "weapon-target", &error));
    Require(!references.Add("missing", player, "streamed", objective,
        SceneReferenceStrength::Weak, {}, &error));
    Require(!error.empty());
    Require(references.Size() == 2);

    const auto incoming = references.Incoming("streamed", objective);
    Require(incoming.size() == 2);
    Require(references.Outgoing("main", player).size() == 1);
    std::vector<std::string> blockers;
    Require(!references.CanDeleteTarget("streamed", objective, &blockers));
    Require(blockers.size() == 1);
    Require(references.Find(blockers.front()) != nullptr);
    Require(!references.DestroyEntity("streamed", objective, &error));
    Require(streamedWorld.FindEntity(objective) != nullptr);

    // A weak reference never blocks deletion. Successful managed deletion removes
    // both weak and strong inbound links instead of leaving stale records behind.
    Require(references.Remove(blockers.front()));
    Require(references.CanDeleteTarget("streamed", objective));
    Require(references.DestroyEntity("streamed", objective, &error));
    Require(error.empty());
    Require(streamedWorld.FindEntity(objective) == nullptr);
    Require(references.Size() == 0);

    // Deleting a source entity also removes its outgoing references.
    const auto sourceTarget = streamedWorld.CreateEntity("Source Target");
    Require(references.Add("main", weapon, "streamed", sourceTarget,
        SceneReferenceStrength::Weak, "outgoing-cleanup", &error));
    Require(references.DestroyEntity("main", weapon, &error));
    Require(mainWorld.FindEntity(weapon) == nullptr);
    Require(references.Size() == 0);

    // Removing a scene removes both inbound and outbound links before the
    // scene owner unregisters or destroys that scene instance.
    const auto mainEntity = mainWorld.CreateEntity("Main Entity");
    const auto streamedEntity = streamedWorld.CreateEntity("Streamed Entity");
    Require(references.Add("main", mainEntity, "streamed", streamedEntity,
        SceneReferenceStrength::Weak, "into-scene", &error));
    Require(references.Add("streamed", streamedEntity, "main", mainEntity,
        SceneReferenceStrength::Strong, "out-of-scene", &error));
    Require(references.RemoveAllForScene("streamed") == 2);
    Require(references.Size() == 0);
    Require(references.RemoveAllForScene("streamed") == 0);

    // Replacing a scene World while reusing the same EntityId must not retarget
    // a reference. A stale source cannot keep a live target artificially locked.
    World oldSourceWorld;
    World replacementSourceWorld;
    World targetWorld;
    constexpr EntityId reusedSourceId = 77;
    constexpr EntityId stableTargetId = 88;
    Require(oldSourceWorld.CreateEntity("Old Source", reusedSourceId) == reusedSourceId);
    Require(replacementSourceWorld.CreateEntity("Replacement Source", reusedSourceId) == reusedSourceId);
    Require(targetWorld.CreateEntity("Stable Target", stableTargetId) == stableTargetId);
    World* resolvedSource = &oldSourceWorld;

    SceneReferenceManager staleSourceReferences;
    staleSourceReferences.SetWorldResolver([&](const std::string& id) -> World* {
        if (id == "source") return resolvedSource;
        if (id == "target") return &targetWorld;
        return nullptr;
    });
    Require(staleSourceReferences.Add("source", reusedSourceId, "target", stableTargetId,
        SceneReferenceStrength::Strong, "old-source", &error));
    const auto oldSourceHandle = staleSourceReferences.All().front().sourceHandle;
    Require(oldSourceWorld.IsAlive(oldSourceHandle));

    resolvedSource = &replacementSourceWorld;
    Require(!staleSourceReferences.Resolve(staleSourceReferences.All().front()));
    Require(!staleSourceReferences.ValidateAll().IsValid());
    // A new entity with the same logical IDs is a distinct endpoint pair, not a
    // duplicate of the stale link captured from the old World.
    Require(staleSourceReferences.Add("source", reusedSourceId, "target", stableTargetId,
        SceneReferenceStrength::Strong, "old-source", &error));
    Require(staleSourceReferences.Remove(staleSourceReferences.All().back().id));
    Require(staleSourceReferences.CanDeleteTarget("target", stableTargetId));
    Require(staleSourceReferences.PruneUnresolved() == 1);
    Require(staleSourceReferences.Size() == 0);

    // Replacing a target World with another World containing the same EntityId
    // must not let the old strong link protect the replacement target.
    World sourceWorld;
    World oldTargetWorld;
    World replacementTargetWorld;
    constexpr EntityId sourceId = 91;
    constexpr EntityId reusedTargetId = 92;
    Require(sourceWorld.CreateEntity("Source", sourceId) == sourceId);
    Require(oldTargetWorld.CreateEntity("Old Target", reusedTargetId) == reusedTargetId);
    Require(replacementTargetWorld.CreateEntity("Replacement Target", reusedTargetId) == reusedTargetId);
    World* resolvedTarget = &oldTargetWorld;

    SceneReferenceManager staleTargetReferences;
    staleTargetReferences.SetWorldResolver([&](const std::string& id) -> World* {
        if (id == "source") return &sourceWorld;
        if (id == "target") return resolvedTarget;
        return nullptr;
    });
    Require(staleTargetReferences.Add("source", sourceId, "target", reusedTargetId,
        SceneReferenceStrength::Strong, "old-target", &error));
    resolvedTarget = &replacementTargetWorld;
    Require(!staleTargetReferences.Resolve(staleTargetReferences.All().front()));
    Require(staleTargetReferences.Add("source", sourceId, "target", reusedTargetId,
        SceneReferenceStrength::Strong, "old-target", &error));
    Require(staleTargetReferences.Remove(staleTargetReferences.All().back().id));
    Require(staleTargetReferences.CanDeleteTarget("target", reusedTargetId));
    Require(staleTargetReferences.PruneUnresolved() == 1);
    Require(staleTargetReferences.Size() == 0);

    // Reusing an EntityId inside the same World increments its generation. The
    // previous strong reference must remain stale and must not protect the new entity.
    World generationSourceWorld;
    World generationTargetWorld;
    constexpr EntityId generationSourceId = 101;
    constexpr EntityId generationTargetId = 102;
    Require(generationSourceWorld.CreateEntity("Original Generation", generationSourceId) == generationSourceId);
    Require(generationTargetWorld.CreateEntity("Generation Target", generationTargetId) == generationTargetId);
    SceneReferenceManager generationReferences;
    generationReferences.SetWorldResolver([&](const std::string& id) -> World* {
        if (id == "source") return &generationSourceWorld;
        if (id == "target") return &generationTargetWorld;
        return nullptr;
    });
    Require(generationReferences.Add("source", generationSourceId, "target", generationTargetId,
        SceneReferenceStrength::Strong, "generation-reuse", &error));
    const EntityHandle originalGeneration = generationReferences.All().front().sourceHandle;
    Require(generationSourceWorld.DestroyEntity(generationSourceId));
    Require(generationSourceWorld.CreateEntity("Reused Generation", generationSourceId) == generationSourceId);
    Require(!generationSourceWorld.IsAlive(originalGeneration));
    Require(!generationReferences.Resolve(generationReferences.All().front()));
    Require(generationReferences.Add("source", generationSourceId, "target", generationTargetId,
        SceneReferenceStrength::Strong, "generation-reuse", &error));
    Require(generationReferences.Remove(generationReferences.All().back().id));
    Require(generationReferences.CanDeleteTarget("target", generationTargetId));
    Require(generationReferences.PruneUnresolved() == 1);
    Require(generationReferences.Size() == 0);

    // Direct World destruction remains detectable and can be explicitly pruned.
    const auto directTarget = targetWorld.CreateEntity("Directly Destroyed");
    Require(staleSourceReferences.Add("source", reusedSourceId, "target", directTarget,
        SceneReferenceStrength::Weak, "direct-world-destruction", &error));
    Require(replacementSourceWorld.DestroyEntity(reusedSourceId));
    Require(!staleSourceReferences.ValidateAll().IsValid());
    Require(staleSourceReferences.PruneUnresolved() == 1);
    Require(staleSourceReferences.Size() == 0);

    // SceneManager owns the reference service and cleans references as part of
    // its real scene-instance and active-scene destruction/replacement paths.
    SceneManager sceneManager;
    Scene& activeScene = sceneManager.NewScene();
    const std::string activeSceneId = activeScene.id;
    const EntityId activeEntity = activeScene.world.CreateEntity("Active Source");
    std::string managedInstanceId;
    Require(sceneManager.InstantiateSceneCopy(activeScene, managedInstanceId, &error));
    Scene* managedInstance = sceneManager.GetSceneInstance(managedInstanceId);
    Require(managedInstance != nullptr && !managedInstance->world.GetEntities().empty());
    const EntityId managedTarget = managedInstance->world.GetEntities().front().id;
    auto& managedReferences = sceneManager.GetSceneReferenceManager();
    Require(managedReferences.Add(activeSceneId, activeEntity, managedInstanceId,
        managedTarget, SceneReferenceStrength::Strong, "instance-target", &error));
    Require(sceneManager.DestroySceneInstance(managedInstanceId));
    Require(managedReferences.Size() == 0);

    // Replacing the active scene invalidates every link into or out of its old World.
    Scene& replacementSource = *sceneManager.GetCurrentScene();
    const std::string replacedSceneId = replacementSource.id;
    const EntityId replacedEntity = replacementSource.world.CreateEntity("Replaced Source");
    std::string secondInstanceId;
    Require(sceneManager.InstantiateSceneCopy(replacementSource, secondInstanceId, &error));
    Scene* secondInstance = sceneManager.GetSceneInstance(secondInstanceId);
    Require(secondInstance != nullptr && !secondInstance->world.GetEntities().empty());
    Require(managedReferences.Add(replacedSceneId, replacedEntity, secondInstanceId,
        secondInstance->world.GetEntities().front().id,
        SceneReferenceStrength::Weak, "replacement-cleanup", &error));
    (void)sceneManager.NewScene();
    Require(managedReferences.Size() == 0);
    Require(sceneManager.DestroySceneInstance(secondInstanceId));

    // Closing the active scene also clears links before its World is released.
    Scene* finalActive = sceneManager.GetCurrentScene();
    Require(finalActive != nullptr);
    const std::string finalSceneId = finalActive->id;
    const EntityId finalEntity = finalActive->world.CreateEntity("Final Source");
    std::string finalInstanceId;
    Require(sceneManager.InstantiateSceneCopy(*finalActive, finalInstanceId, &error));
    Scene* finalInstance = sceneManager.GetSceneInstance(finalInstanceId);
    Require(finalInstance != nullptr && !finalInstance->world.GetEntities().empty());
    Require(managedReferences.Add(finalSceneId, finalEntity, finalInstanceId,
        finalInstance->world.GetEntities().front().id,
        SceneReferenceStrength::Weak, "close-cleanup", &error));
    sceneManager.Close();
    Require(managedReferences.Size() == 0);
    Require(sceneManager.DestroySceneInstance(finalInstanceId));
    return 0;
}
