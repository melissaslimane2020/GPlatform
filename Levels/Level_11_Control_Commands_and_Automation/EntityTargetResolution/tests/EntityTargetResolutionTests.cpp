#include "GPlatform/Scene/EntityTargetResolver.hpp"
#include "GPlatform/Scene/SceneCommandProcessor.hpp"
#include "GPlatform/Scene/TransformComponent.hpp"

#include <cassert>
#include <string>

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
        query.expectedWorldId = world.GetWorldId();
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.Succeeded() && result.entity == guard);
        assert(result.source == EntityTargetSource::WorldEntityId);
        assert(result.scopeWorldId == world.GetWorldId());
    }
    {
        EntityTargetQuery query;
        query.exactName = "  guard alpha \t";
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.Succeeded() && result.entity == guard);
        assert(result.source == EntityTargetSource::ExactName);
    }
    {
        EntityTargetQuery query;
        query.selection = world.GetHandle(player);
        query.useSelection = true;
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.Succeeded() && result.entity == player);
        assert(result.source == EntityTargetSource::CurrentSelection);
    }
    {
        World otherWorld;
        const EntityId sameNumericId = otherWorld.CreateEntity("Other World Entity", guard);
        assert(sameNumericId == guard);
        EntityTargetQuery query;
        query.handle = otherWorld.GetHandle(sameNumericId);
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.status == EntityTargetStatus::StaleHandle);
        assert(!result.Succeeded());
    }
    {
        EntityTargetQuery query;
        query.id = guard;
        query.expectedWorldId = world.GetWorldId() + 1;
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.status == EntityTargetStatus::InvalidScope);
        assert(result.scopeWorldId == world.GetWorldId());
    }
    {
        EntityTargetQuery query;
        query.handle = EntityHandle{guard, 0, world.GetWorldId()};
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.status == EntityTargetStatus::InvalidRequest);
    }
    {
        EntityTargetQuery query;
        query.selection = world.GetHandle(player);
        // A selection reference without explicit useSelection is not ignored.
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.status == EntityTargetStatus::InvalidRequest);
    }
    {
        EntityTargetQuery query;
        query.useSelection = true;
        query.selection = EntityHandle{player, 0, world.GetWorldId()};
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.status == EntityTargetStatus::InvalidRequest);
    }
    {
        world.CreateEntity("Guard Alpha");
        EntityTargetQuery query;
        query.exactName = "Guard Alpha";
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.status == EntityTargetStatus::Ambiguous);
        assert(result.entity == 0 && !result.handle);
        assert(result.candidates.size() == 2);
        assert(result.candidateHandles.size() == 2);
        assert(result.candidates[0] < result.candidates[1]);
    }
    {
        EntityTargetQuery query;
        query.id = 999999;
        query.selection = guardHandle;
        query.useSelection = true;
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.status == EntityTargetStatus::InvalidRequest);
    }
    {
        EntityTargetQuery query;
        query.exactName = std::string(EntityTargetResolver::MaxExactNameBytes + 1, 'x');
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.status == EntityTargetStatus::InvalidRequest);
    }
    {
        EntityTargetQuery query;
        query.exactName = "   \t";
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.status == EntityTargetStatus::InvalidRequest);
    }
    {
        EntityTargetQuery query;
        query.exactName = "Missing";
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.status == EntityTargetStatus::NotFound);
        assert(result.entity == 0 && !result.handle);
    }
    {
        const auto cursor = world.GetChangeCursor();
        EntityTargetQuery query;
        query.exactName = "Player";
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.Succeeded());
        assert(world.GetChangeCursor() == cursor);
    }
    {
        assert(world.DestroyEntity(guard));
        EntityTargetQuery query;
        query.handle = guardHandle;
        const auto result = EntityTargetResolver::Resolve(world, query);
        assert(result.status == EntityTargetStatus::StaleHandle);
    }
    {
        World reuseWorld;
        const EntityId reused = reuseWorld.CreateEntity("Before");
        const EntityHandle oldHandle = reuseWorld.GetHandle(reused);
        assert(reuseWorld.DestroyEntity(oldHandle));
        const EntityId replacement = reuseWorld.CreateEntity("After", reused);
        assert(replacement == reused);
        assert(reuseWorld.GetHandle(replacement).generation != oldHandle.generation);
        EntityTargetQuery query;
        query.handle = oldHandle;
        const auto result = EntityTargetResolver::Resolve(reuseWorld, query);
        assert(result.status == EntityTargetStatus::StaleHandle);
    }
    {
        World crowded;
        for (std::size_t i = 0; i <= EntityTargetResolver::MaxCandidates; ++i)
            crowded.CreateEntity("Repeated");
        EntityTargetQuery query;
        query.exactName = "Repeated";
        const auto result = EntityTargetResolver::Resolve(crowded, query);
        assert(result.status == EntityTargetStatus::ResourceLimitExceeded);
        assert(result.entity == 0 && !result.handle);
        assert(result.candidates.empty() && result.candidateHandles.empty());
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
        const EntityId target = scene.world.CreateEntity("Scoped Target");
        scene.world.AddComponent<TransformComponent>(target);
        EntityTargetQuery query;
        query.id = target;
        query.expectedWorldId = scene.world.GetWorldId() + 1;
        const auto report = SceneCommandProcessor::Apply(L"move x=77", scene, query);
        assert(report.appliedCommands == 0);
        assert(report.rejectedCommands == 1);
        assert(!scene.dirty);
        const auto* transform = scene.world.GetComponent<TransformComponent>(target);
        assert(transform && transform->position[0] == 0.0f);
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
