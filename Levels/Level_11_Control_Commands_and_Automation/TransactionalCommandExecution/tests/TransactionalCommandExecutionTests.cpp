#include "GPlatform/Scene/SceneCommandExecutionTransaction.hpp"

#include <cassert>
#include <cmath>

using namespace GPlatform::Scene;

int main()
{
    {
        Scene scene;
        const EntityId target = scene.world.CreateEntity("Before");
        auto* transform = scene.world.GetComponent<TransformComponent>(target);
        assert(transform != nullptr);
        transform->position[0] = 4.0f;
        scene.dirty = false;

        EntityId transient = 0;
        {
            SceneCommandExecutionTransaction transaction(scene, target);
            scene.world.FindEntity(target)->name = "After";
            scene.world.GetComponent<TransformComponent>(target)->position[0] = 99.0f;
            transient = scene.world.CreateEntity("Transient");
            transaction.TrackCreated(transient);
            scene.dirty = true;
            transaction.Rollback();
            transaction.Rollback(); // Rollback must be idempotent.
        }

        assert(scene.world.FindEntity(target) != nullptr);
        assert(scene.world.FindEntity(target)->name == "Before");
        const auto* restored = scene.world.GetComponent<TransformComponent>(target);
        assert(restored != nullptr);
        assert(std::abs(restored->position[0] - 4.0f) < 0.0001f);
        assert(scene.world.FindEntity(transient) == nullptr);
        assert(!scene.dirty);
    }

    {
        Scene scene;
        const EntityId target = scene.world.CreateEntity("Committed");
        {
            SceneCommandExecutionTransaction transaction(scene, target);
            scene.world.FindEntity(target)->name = "Committed Rename";
            transaction.Commit();
        }
        assert(scene.world.FindEntity(target)->name == "Committed Rename");
    }

    {
        Scene scene;
        const EntityId target = scene.world.CreateEntity("CreatedWithoutCommit");
        const std::size_t initialCount = scene.world.EntityCount();
        {
            SceneCommandExecutionTransaction transaction(scene, target);
            const EntityId created = scene.world.CreateEntity("Uncommitted");
            transaction.TrackCreated(created);
        }
        assert(scene.world.EntityCount() == initialCount);
    }

    return 0;
}
