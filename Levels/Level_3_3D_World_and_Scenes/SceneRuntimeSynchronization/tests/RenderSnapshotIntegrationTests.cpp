#include "GPlatform/Scene/RenderSnapshot.hpp"
#include "GPlatform/Transform/TransformComponent.hpp"
#include "GPlatform/Transform/TransformSystem.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>

using namespace GPlatform::Scene;

namespace
{
    bool Near(const float left, const float right) noexcept
    {
        return std::abs(left - right) < 0.0001f;
    }

    bool ContainsHandle(const RenderSnapshot& snapshot, const EntityHandle handle)
    {
        return std::any_of(snapshot.Items().begin(), snapshot.Items().end(),
            [handle](const RenderSnapshotItem& item) { return item.entity == handle; });
    }
}

int main()
{
    World world;
    GPlatform::Transform::TransformSystem transforms(world);

    const EntityId firstId = world.CreateEntity("snapshot-first");
    ModelComponent firstModel;
    firstModel.assetGuid = "mesh-first";
    world.AddComponent<ModelComponent>(firstId, firstModel);

    GPlatform::Transform::TransformComponent firstTransform;
    firstTransform.position[0] = 4.0f;
    firstTransform.position[1] = 2.0f;
    if (!transforms.SetLocal(firstId, firstTransform)) return 1;

    const EntityHandle firstHandle = world.GetHandle(firstId);
    const std::uint64_t firstCursor = world.GetChangeCursor();
    const auto firstSnapshot = RenderSnapshotBuilder::Build(world, transforms, 100);
    if (!firstSnapshot || firstSnapshot->WorldId() != world.GetWorldId() ||
        firstSnapshot->Frame() != 100 || firstSnapshot->JournalCursor() != firstCursor ||
        firstSnapshot->Size() != 1 || firstSnapshot->Items().front().entity != firstHandle)
        return 2;
    if (!Near(firstSnapshot->Items().front().worldMatrix[3], 4.0f) ||
        !Near(firstSnapshot->Items().front().worldMatrix[7], 2.0f))
        return 3;

    // Mutating the live transform and creating another renderable must produce
    // a newer snapshot without changing the already-published frame.
    GPlatform::Transform::TransformComponent movedTransform = firstTransform;
    movedTransform.position[0] = 19.0f;
    movedTransform.position[1] = -3.0f;
    if (!transforms.SetLocal(firstId, movedTransform)) return 4;

    const EntityId secondId = world.CreateEntity("snapshot-second");
    ModelComponent secondModel;
    secondModel.assetGuid = "mesh-second";
    world.AddComponent<ModelComponent>(secondId, secondModel);
    GPlatform::Transform::TransformComponent secondTransform;
    secondTransform.position[0] = -8.0f;
    if (!transforms.SetLocal(secondId, secondTransform)) return 5;
    const EntityHandle secondHandle = world.GetHandle(secondId);

    const std::uint64_t secondCursor = world.GetChangeCursor();
    const auto secondSnapshot = RenderSnapshotBuilder::Build(world, transforms, 101);
    if (!secondSnapshot || secondSnapshot->WorldId() != firstSnapshot->WorldId() ||
        secondSnapshot->Frame() != 101 || secondSnapshot->JournalCursor() != secondCursor ||
        secondSnapshot->JournalCursor() <= firstSnapshot->JournalCursor() ||
        secondSnapshot->Size() != 2 || !ContainsHandle(*secondSnapshot, firstHandle) ||
        !ContainsHandle(*secondSnapshot, secondHandle))
        return 6;
    if (!Near(secondSnapshot->Items()[0].worldMatrix[3], 19.0f) ||
        !Near(secondSnapshot->Items()[0].worldMatrix[7], -3.0f))
        return 7;

    // Published snapshots own copied values, not pointers into mutable ECS
    // component storage. Later edits cannot rewrite an earlier render frame.
    if (firstSnapshot->Size() != 1 ||
        firstSnapshot->Items().front().meshAssetGuid != "mesh-first" ||
        !Near(firstSnapshot->Items().front().worldMatrix[3], 4.0f) ||
        !Near(firstSnapshot->Items().front().worldMatrix[7], 2.0f))
        return 8;

    // Deletion must disappear from the next snapshot. The old generation-
    // checked handle remains stale even if the World later reuses its entity ID.
    if (!world.DestroyEntity(firstHandle) || world.IsAlive(firstHandle) ||
        world.FindEntity(firstHandle) != nullptr ||
        world.GetComponent<ModelComponent>(firstHandle) != nullptr ||
        world.DestroyEntity(firstHandle))
        return 9;

    const std::uint64_t deletionCursor = world.GetChangeCursor();
    const auto afterDelete = RenderSnapshotBuilder::Build(world, transforms, 102);
    if (!afterDelete || afterDelete->Frame() != 102 ||
        afterDelete->JournalCursor() != deletionCursor ||
        afterDelete->JournalCursor() <= secondSnapshot->JournalCursor() ||
        afterDelete->Size() != 1 || ContainsHandle(*afterDelete, firstHandle) ||
        !ContainsHandle(*afterDelete, secondHandle))
        return 10;

    const EntityId replacementId = world.CreateEntity("snapshot-replacement");
    ModelComponent replacementModel;
    replacementModel.assetGuid = "mesh-replacement";
    world.AddComponent<ModelComponent>(replacementId, replacementModel);
    const EntityHandle replacementHandle = world.GetHandle(replacementId);
    if (!replacementHandle || world.IsAlive(firstHandle) ||
        world.GetComponent<ModelComponent>(firstHandle) != nullptr ||
        world.DestroyEntity(firstHandle))
        return 11;
    if (replacementHandle.id == firstHandle.id &&
        replacementHandle.generation == firstHandle.generation)
        return 12;

    const std::uint64_t replacementCursor = world.GetChangeCursor();
    const auto finalSnapshot = RenderSnapshotBuilder::Build(world, transforms, 103);
    if (!finalSnapshot || finalSnapshot->Frame() != 103 ||
        finalSnapshot->JournalCursor() != replacementCursor ||
        finalSnapshot->JournalCursor() <= afterDelete->JournalCursor() ||
        finalSnapshot->Size() != 2 || ContainsHandle(*finalSnapshot, firstHandle) ||
        !ContainsHandle(*finalSnapshot, secondHandle) ||
        !ContainsHandle(*finalSnapshot, replacementHandle))
        return 13;

    // All previously published generations remain immutable after subsequent
    // entity creation/deletion and snapshot construction.
    if (firstSnapshot->Size() != 1 ||
        firstSnapshot->Items().front().entity != firstHandle ||
        !Near(firstSnapshot->Items().front().worldMatrix[3], 4.0f) ||
        secondSnapshot->Size() != 2 ||
        !ContainsHandle(*secondSnapshot, firstHandle) ||
        !ContainsHandle(*secondSnapshot, secondHandle) ||
        afterDelete->Size() != 1 || ContainsHandle(*afterDelete, firstHandle))
        return 14;

    std::cout << "Render snapshot integration tests passed.\\n";
    return 0;
}
