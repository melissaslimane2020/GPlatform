#include "GPlatform/Renderer/RenderItemExtractor.hpp"

#include <utility>

namespace GPlatform::Renderer
{
    RenderItemBatch RenderItemExtractor::Extract(
        const Scene::RenderSnapshot& snapshot)
    {
        RenderItemBatch batch;
        batch.worldId = snapshot.WorldId();
        batch.frame = snapshot.Frame();
        batch.journalCursor = snapshot.JournalCursor();
        batch.items.reserve(snapshot.Size());

        for (const Scene::RenderSnapshotItem& source : snapshot.Items())
        {
            RenderItem item;
            item.entity = source.entity;
            item.worldMatrix = source.worldMatrix;
            item.meshAssetGuid = source.meshAssetGuid;
            item.meshAssetReference = source.meshAssetReference;
            item.materialAssetGuid = source.materialAssetGuid;
            item.materialAssetReference = source.materialAssetReference;
            item.worldBounds = source.worldBounds;
            item.hasWorldBounds = source.hasWorldBounds;
            batch.items.push_back(std::move(item));
        }

        return batch;
    }
}
