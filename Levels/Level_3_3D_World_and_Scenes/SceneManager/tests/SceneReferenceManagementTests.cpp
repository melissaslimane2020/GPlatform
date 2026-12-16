#include "GPlatform/Scene/SceneReferenceManager.hpp"
#include <cstdlib>
#include <string>
#include <vector>

namespace { void Require(bool value) { if (!value) std::abort(); } }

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

    const auto validation = references.ValidateAll();
    Require(validation.IsValid() && validation.valid == 2);
    Require(mainWorld.DestroyEntity(player));
    Require(!references.ValidateAll().IsValid());
    Require(references.PruneUnresolved() == 1);
    Require(references.Size() == 1);
    Require(references.CanDeleteTarget("streamed", objective));
    Require(references.Remove(references.All().front().id));
    Require(!references.Remove("not-a-reference"));
    Require(references.Size() == 0);

    const auto protectedTarget = streamedWorld.CreateEntity("Protected Target");
    Require(references.Add("main", weapon, "streamed", protectedTarget,
        SceneReferenceStrength::Strong, "required-target", &error));
    Require(!references.DestroyEntity("streamed", protectedTarget, &error));
    Require(streamedWorld.FindEntity(protectedTarget) != nullptr);
    const auto protectedReferenceId = references.All().front().id;
    Require(references.Remove(protectedReferenceId));
    Require(references.DestroyEntity("streamed", protectedTarget, &error));
    Require(streamedWorld.FindEntity(protectedTarget) == nullptr);
    return 0;
}
