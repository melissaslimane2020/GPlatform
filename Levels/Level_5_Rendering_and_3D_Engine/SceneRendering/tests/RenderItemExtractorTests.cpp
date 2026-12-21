#include "GPlatform/Renderer/RenderItemExtractor.hpp"
#include "GPlatform/Transform/TransformSystem.hpp"

#include <cmath>
#include <iostream>
#include <optional>

namespace
{
    bool Near(const float left, const float right) noexcept
    {
        return std::abs(left - right) < 0.0001f;
    }
}

int main()
{
    using namespace GPlatform;
    using namespace GPlatform::Scene;

    World world;
    const EntityId entity = world.CreateEntity("renderable");

    ModelComponent model;
    model.assetGuid = "mesh-guid";
    model.assetReference.assetGuid = "mesh-reference-guid";
    model.assetReference.expectedType = Project::AssetType::Model;
    world.AddComponent<ModelComponent>(entity, model);

    MaterialComponent material;
    material.assetGuid = "material-guid";
    material.assetReference.assetGuid = "material-reference-guid";
    material.assetReference.expectedType = Project::AssetType::Material;
    world.AddComponent<MaterialComponent>(entity, material);

    Transform::TransformSystem transforms(world);
    Transform::TransformComponent local;
    local.position[0] = 12.0f;
    if (!transforms.SetLocal(entity, local)) return 1;

    const auto boundsProvider = [](const ModelComponent&, const MaterialComponent*)
        -> std::optional<RenderBounds>
    {
        return RenderBounds{{-1.0f, -2.0f, -3.0f}, {1.0f, 2.0f, 3.0f}};
    };

    const auto snapshot = RenderSnapshotBuilder::Build(world, transforms, 73, boundsProvider);
    if (!snapshot || snapshot->Size() != 1) return 2;

    const Renderer::RenderItemBatch batch = Renderer::RenderItemExtractor::Extract(*snapshot);
    if (batch.worldId != snapshot->WorldId() ||
        batch.frame != 73 ||
        batch.journalCursor != snapshot->JournalCursor() ||
        batch.items.size() != 1)
        return 3;

    const Renderer::RenderItem& item = batch.items.front();
    if (item.entity != snapshot->Items().front().entity ||
        item.meshAssetGuid != "mesh-guid" ||
        item.meshAssetReference.assetGuid != "mesh-reference-guid" ||
        item.meshAssetReference.expectedType != Project::AssetType::Model ||
        item.materialAssetGuid != "material-guid" ||
        item.materialAssetReference.assetGuid != "material-reference-guid" ||
        item.materialAssetReference.expectedType != Project::AssetType::Material ||
        !item.hasWorldBounds)
        return 4;

    if (!Near(item.worldMatrix[3], 12.0f) ||
        !Near(item.worldBounds.minimum[0], 11.0f) ||
        !Near(item.worldBounds.maximum[0], 13.0f) ||
        !Near(item.worldBounds.minimum[1], -2.0f) ||
        !Near(item.worldBounds.maximum[2], 3.0f))
        return 5;

    // The extracted batch is a value copy, independent of later World changes.
    Transform::TransformComponent moved = local;
    moved.position[0] = 99.0f;
    if (!transforms.SetLocal(entity, moved)) return 6;
    world.UpdateComponent<ModelComponent>(entity,
        [](ModelComponent& current) { current.assetGuid = "replacement-mesh"; });

    const auto nextSnapshot = RenderSnapshotBuilder::Build(world, transforms, 74);
    const auto nextBatch = Renderer::RenderItemExtractor::Extract(*nextSnapshot);
    if (nextBatch.items.front().meshAssetGuid != "replacement-mesh" ||
        !Near(nextBatch.items.front().worldMatrix[3], 99.0f))
        return 7;
    if (item.meshAssetGuid != "mesh-guid" || !Near(item.worldMatrix[3], 12.0f))
        return 8;

    // Empty snapshots produce valid empty batches with their provenance intact.
    World emptyWorld;
    Transform::TransformSystem emptyTransforms(emptyWorld);
    const auto emptySnapshot = RenderSnapshotBuilder::Build(emptyWorld, emptyTransforms, 75);
    const auto emptyBatch = Renderer::RenderItemExtractor::Extract(*emptySnapshot);
    if (!emptyBatch.items.empty() || emptyBatch.worldId != emptyWorld.GetWorldId() ||
        emptyBatch.frame != 75)
        return 9;

    std::cout << "Scene rendering extraction tests passed.\n";
    return 0;
}
