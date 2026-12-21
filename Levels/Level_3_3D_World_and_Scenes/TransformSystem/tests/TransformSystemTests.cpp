#include "GPlatform/Transform/TransformSystem.hpp"

#include <cmath>
#include <cstdlib>

namespace
{
    void Require(bool value)
    {
        if (!value) std::abort();
    }

    bool Near(float actual, float expected)
    {
        return std::fabs(actual - expected) < 0.0001f;
    }
}

int main()
{
    using namespace GPlatform::Scene;
    using namespace GPlatform::Transform;

    World world;
    const EntityId root = world.CreateEntity("Root");
    const EntityId child = world.CreateEntity("Child");
    const EntityId grandchild = world.CreateEntity("Grandchild");
    const EntityId sibling = world.CreateEntity("Sibling");
    const EntityId alternateRoot = world.CreateEntity("AlternateRoot");

    Require(world.SetParent(child, root));
    Require(world.SetParent(grandchild, child));
    Require(world.SetParent(sibling, root));

    TransformSystem transforms(world);
    TransformComponent rootLocal;
    rootLocal.position[0] = 10.0f;
    rootLocal.scale[0] = 2.0f;
    Require(transforms.SetLocal(root, rootLocal));

    TransformComponent childLocal;
    childLocal.position[1] = 3.0f;
    Require(transforms.SetLocal(child, childLocal));

    TransformComponent grandchildLocal;
    grandchildLocal.position[2] = 4.0f;
    Require(transforms.SetLocal(grandchild, grandchildLocal));

    TransformComponent siblingLocal;
    siblingLocal.position[0] = 7.0f;
    Require(transforms.SetLocal(sibling, siblingLocal));

    TransformComponent readBack;
    Require(transforms.GetLocal(root, readBack));
    Require(readBack.position[0] == 10.0f);
    Require(readBack.scale[0] == 2.0f);

    WorldTransform worldTransform;
    Require(transforms.GetWorld(grandchild, worldTransform));
    Require(Near(worldTransform.matrix[3], 10.0f));
    Require(Near(worldTransform.matrix[7], 3.0f));
    Require(Near(worldTransform.matrix[11], 4.0f));

    // Repeated reads must reuse the evaluated world matrix, not recompute the chain.
    Require(transforms.GetWorld(grandchild, worldTransform));
    auto statistics = transforms.GetCacheStatistics();
    Require(statistics.worldEvaluations == 3);
    Require(statistics.worldCacheHits >= 1);

    // A parent-local edit invalidates the parent and every descendant.
    rootLocal.position[0] = 20.0f;
    Require(transforms.SetLocal(root, rootLocal));
    Require(transforms.GetWorld(grandchild, worldTransform));
    Require(Near(worldTransform.matrix[3], 20.0f));
    Require(Near(worldTransform.matrix[7], 3.0f));
    Require(Near(worldTransform.matrix[11], 4.0f));
    statistics = transforms.GetCacheStatistics();
    Require(statistics.worldEvaluations == 6);
    Require(statistics.invalidatedEntries >= 3);

    // Prime a separate branch, then prove that a child edit preserves its cache.
    Require(transforms.GetWorld(sibling, worldTransform));
    Require(Near(worldTransform.matrix[3], 34.0f));
    childLocal.position[1] = 5.0f;
    Require(transforms.SetLocal(child, childLocal));
    const auto evaluationsBeforeSiblingRead = transforms.GetCacheStatistics().worldEvaluations;
    Require(transforms.GetWorld(sibling, worldTransform));
    Require(Near(worldTransform.matrix[3], 34.0f));
    Require(transforms.GetCacheStatistics().worldEvaluations == evaluationsBeforeSiblingRead);

    // Reparenting changes the world transform of the moved subtree but not the
    // old parent's remaining children.
    TransformComponent alternateLocal;
    alternateLocal.position[0] = 100.0f;
    Require(transforms.SetLocal(alternateRoot, alternateLocal));
    Require(world.SetParent(child, alternateRoot));
    Require(transforms.GetWorld(grandchild, worldTransform));
    Require(Near(worldTransform.matrix[3], 100.0f));
    Require(Near(worldTransform.matrix[7], 5.0f));
    Require(Near(worldTransform.matrix[11], 4.0f));
    Require(transforms.GetWorld(sibling, worldTransform));
    Require(Near(worldTransform.matrix[3], 34.0f));

    // Direct ECS mutation is detected by comparing the cached local snapshot.
    auto* mutableChild = world.GetComponent<TransformComponent>(child);
    Require(mutableChild != nullptr);
    mutableChild->position[0] = 3.0f;
    Require(transforms.GetWorld(grandchild, worldTransform));
    Require(Near(worldTransform.matrix[3], 103.0f));

    // Rotation and translation compose using the documented row-major,
    // column-vector convention (a 90-degree Z parent rotates child +X to +Y).
    const EntityId rotatedRoot = world.CreateEntity("RotatedRoot");
    const EntityId rotatedChild = world.CreateEntity("RotatedChild");
    Require(world.SetParent(rotatedChild, rotatedRoot));
    TransformComponent rotatedParent;
    rotatedParent.position[0] = 3.0f;
    rotatedParent.position[1] = 4.0f;
    rotatedParent.rotation[2] = 1.57079632679f;
    Require(transforms.SetLocal(rotatedRoot, rotatedParent));
    TransformComponent rotatedLocal;
    rotatedLocal.position[0] = 2.0f;
    Require(transforms.SetLocal(rotatedChild, rotatedLocal));
    Require(transforms.GetWorld(rotatedChild, worldTransform));
    Require(Near(worldTransform.matrix[3], 3.0f));
    Require(Near(worldTransform.matrix[7], 6.0f));

    // World::SetParent owns cycle and invalid-parent rejection.
    Require(!world.SetParent(rotatedRoot, rotatedChild));
    Require(!world.SetParent(rotatedChild, 999999));
    Require(!transforms.GetWorld(999999, worldTransform));


    // Detaching a parent preserves the child's local transform and invalidates
    // the complete moved subtree. Reattaching recomputes from the new ancestor.
    Require(world.SetParent(child, 0));
    Require(transforms.GetWorld(grandchild, worldTransform));
    Require(Near(worldTransform.matrix[3], 3.0f));
    Require(Near(worldTransform.matrix[7], 5.0f));
    Require(Near(worldTransform.matrix[11], 4.0f));
    Require(world.SetParent(child, root));
    Require(transforms.GetWorld(grandchild, worldTransform));
    Require(Near(worldTransform.matrix[3], 26.0f));
    Require(Near(worldTransform.matrix[7], 5.0f));
    Require(Near(worldTransform.matrix[11], 4.0f));

    // Destroying an ancestor recursively destroys its descendants in World.
    // The transform cache must discard every removed entity and never return a
    // previously cached world matrix for an entity whose lifetime has ended.
    const EntityId doomedRoot = world.CreateEntity("DoomedRoot");
    const EntityId doomedChild = world.CreateEntity("DoomedChild");
    const EntityId doomedGrandchild = world.CreateEntity("DoomedGrandchild");
    Require(world.SetParent(doomedChild, doomedRoot));
    Require(world.SetParent(doomedGrandchild, doomedChild));
    Require(transforms.SetLocal(doomedRoot, TransformComponent{}));
    Require(transforms.SetLocal(doomedChild, TransformComponent{}));
    Require(transforms.SetLocal(doomedGrandchild, TransformComponent{}));
    Require(transforms.GetWorld(doomedGrandchild, worldTransform));
    Require(world.DestroyEntity(doomedRoot));
    Require(!world.FindEntity(doomedRoot));
    Require(!world.FindEntity(doomedChild));
    Require(!world.FindEntity(doomedGrandchild));
    Require(!transforms.GetWorld(doomedRoot, worldTransform));
    Require(!transforms.GetWorld(doomedChild, worldTransform));
    Require(!transforms.GetWorld(doomedGrandchild, worldTransform));
    // A subsequent live query replays the destruction journal and reclaims all
    // three cached entries, even though reads of dead IDs return before syncing.
    const auto invalidationsBeforeDestroySync = transforms.GetCacheStatistics().invalidatedEntries;
    Require(transforms.GetWorld(root, worldTransform));
    Require(transforms.GetCacheStatistics().invalidatedEntries
        >= invalidationsBeforeDestroySync + 3);

    const EntityId missing = world.CreateEntity("NoTransform");
    Require(transforms.Ensure(missing));
    Require(transforms.GetLocal(missing, readBack));
    Require(readBack.position[0] == 0.0f);
    Require(readBack.scale[0] == 1.0f);
    return 0;
}
