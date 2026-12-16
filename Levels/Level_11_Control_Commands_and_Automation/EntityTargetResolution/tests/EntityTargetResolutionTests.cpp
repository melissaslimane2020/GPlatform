#include "GPlatform/Scene/EntityTargetResolver.hpp"
#include "GPlatform/Scene/SceneCommandProcessor.hpp"

#include <cassert>

using namespace GPlatform::Scene;

int main()
{
    World world;
    const EntityId guard = world.CreateEntity("Guard Alpha");
    const EntityId player = world.CreateEntity("Player");
    const EntityHandle guardHandle = world.GetHandle(guard);

    {
        EntityTargetQuery query;
        query.id = guard;
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.Succeeded() && result.entity == guard);
    }
    {
        EntityTargetQuery query;
        query.exactName = "guard alpha";
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.Succeeded() && result.entity == guard);
    }
    {
        EntityTargetQuery query;
        query.selection = world.GetHandle(player);
        query.useSelection = true;
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.Succeeded() && result.entity == player);
    }
    {
        world.CreateEntity("Guard Alpha");
        EntityTargetQuery query;
        query.exactName = "Guard Alpha";
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.status == EntityTargetStatus::Ambiguous);
        assert(result.candidates.size() == 2);
    }
    {
        EntityTargetQuery query;
        query.id = 999999;
        query.selection = guardHandle;
        query.useSelection = true;
        // Multiple selector sources are rejected, never guessed.
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.status == EntityTargetStatus::InvalidRequest);
    }
    {
        assert(world.DestroyEntity(guard));
        EntityTargetQuery query;
        query.handle = guardHandle;
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.status == EntityTargetStatus::StaleHandle);
    }
    {
        EntityTargetQuery query;
        query.exactName = "Missing";
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.status == EntityTargetStatus::NotFound);
    }
    {
        Scene scene;
        const EntityId named = scene.world.CreateEntity("Target Soldier");
        scene.world.AddComponent<TransformComponent>(named);
        EntityTargetQuery query;
        query.exactName = "target soldier";
        const auto report = SceneCommandProcessor::Apply(L"move x=4", scene, query);
        assert(report.appliedCommands == 1);
        assert(report.selectedEntity == named);
        const auto* transform = scene.world.GetComponent<TransformComponent>(named);
        assert(transform && transform->position[0] == 4.0f);
    }
    {
        Scene scene;
        scene.world.CreateEntity("Duplicate");
        scene.world.CreateEntity("Duplicate");
        EntityTargetQuery query;
        query.exactName = "Duplicate";
        const auto report = SceneCommandProcessor::Apply(L"move x=99", scene, query);
        assert(report.appliedCommands == 0);
        assert(report.rejectedCommands == 1);
        assert(!scene.dirty);
    }
    return 0;
}
