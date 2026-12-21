#include "GPlatform/Scene/RenderSnapshot.hpp"
#include "GPlatform/Transform/TransformSystem.hpp"

#include <cmath>
#include <iostream>
#include <memory>

using namespace GPlatform::Scene;

namespace
{
    bool Near(const float left, const float right) noexcept
    {
        return std::abs(left - right) < 0.0001f;
    }
}

int main()
{
    World world;
    const EntityId entity = world.CreateEntity("renderable");
    ModelComponent model;
    model.assetGuid = "mesh-guid";
    world.AddComponent<ModelComponent>(entity, model);

    MaterialComponent material;
    material.assetGuid = "material-guid";
    world.AddComponent<MaterialComponent>(entity, material);

    GPlatform::Transform::TransformSystem transforms(world);
    GPlatform::Transform::TransformComponent local;
    local.position[0] = 10.0f;
    if (!transforms.SetLocal(entity, local)) return 1;

    const EntityHandle handle = world.GetHandle(entity);
    const std::uint64_t cursor = world.GetChangeCursor();
    const auto boundsProvider = [](const ModelComponent&, const MaterialComponent* foundMaterial)
        -> std::optional<RenderBounds>
    {
        if (!foundMaterial || foundMaterial->assetGuid != "material-guid") return std::nullopt;
        return RenderBounds{{-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 1.0f}};
    };

    const auto snapshot = RenderSnapshotBuilder::Build(world, transforms, 42, boundsProvider);
    if (!snapshot || snapshot->WorldId() != world.GetWorldId() ||
        snapshot->Frame() != 42 || snapshot->JournalCursor() != cursor ||
        snapshot->Size() != 1)
        return 2;

    const auto& item = snapshot->Items().front();
    if (item.entity != handle || item.meshAssetGuid != "mesh-guid" ||
        item.materialAssetGuid != "material-guid" || !item.hasWorldBounds)
        return 3;
    if (!Near(item.worldMatrix[3], 10.0f) ||
        !Near(item.worldBounds.minimum[0], 9.0f) ||
        !Near(item.worldBounds.maximum[0], 11.0f) ||
        !Near(item.worldBounds.minimum[1], -1.0f) ||
        !Near(item.worldBounds.maximum[1], 1.0f))
        return 4;

    // Snapshot values must remain unchanged after live ECS mutation.
    GPlatform::Transform::TransformComponent moved = local;
    moved.position[0] = 25.0f;
    if (!transforms.SetLocal(entity, moved)) return 5;
    world.UpdateComponent<ModelComponent>(entity,
        [](ModelComponent& current) { current.assetGuid = "replacement-mesh"; });
    const auto nextSnapshot = RenderSnapshotBuilder::Build(world, transforms, 43, boundsProvider);
    if (nextSnapshot->Items().front().meshAssetGuid != "replacement-mesh" ||
        !Near(nextSnapshot->Items().front().worldMatrix[3], 25.0f))
        return 6;
    if (snapshot->Items().front().meshAssetGuid != "mesh-guid" ||
        !Near(snapshot->Items().front().worldMatrix[3], 10.0f) ||
        !Near(snapshot->Items().front().worldBounds.minimum[0], 9.0f))
        return 7;

    // A mesh without a material or bounds remains a valid render item; absence
    // is explicit rather than represented by fabricated resource IDs or bounds.
    const EntityId unbound = world.CreateEntity("unbound-renderable");
    ModelComponent unboundModel;
    unboundModel.assetGuid = "unbound-mesh";
    world.AddComponent<ModelComponent>(unbound, unboundModel);
    const auto sparseSnapshot = RenderSnapshotBuilder::Build(world, transforms, 44);
    if (sparseSnapshot->Size() != 2 || sparseSnapshot->Items().back().hasWorldBounds ||
        !sparseSnapshot->Items().back().materialAssetGuid.empty())
        return 8;

    if (!world.DestroyEntity(handle) || world.IsAlive(handle)) return 9;
    if (snapshot->Items().front().entity != handle) return 10;

    std::cout << "Render snapshot tests passed.\n";
    return 0;
}
