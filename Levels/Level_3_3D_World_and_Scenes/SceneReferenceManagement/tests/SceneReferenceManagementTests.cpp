#include "GPlatform/Scene/SceneReferenceManager.hpp"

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

    // Direct World destruction remains detectable and can be explicitly pruned.
    const auto directTarget = targetWorld.CreateEntity("Directly Destroyed");
    Require(staleSourceReferences.Add("source", reusedSourceId, "target", directTarget,
        SceneReferenceStrength::Weak, "direct-world-destruction", &error));
    Require(replacementSourceWorld.DestroyEntity(reusedSourceId));
    Require(!staleSourceReferences.ValidateAll().IsValid());
    Require(staleSourceReferences.PruneUnresolved() == 1);
    Require(staleSourceReferences.Size() == 0);
    return 0;
}
