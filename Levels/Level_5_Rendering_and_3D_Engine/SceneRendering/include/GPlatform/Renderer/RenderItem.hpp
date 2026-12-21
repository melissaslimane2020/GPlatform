#pragma once

#include "GPlatform/Scene/RenderSnapshot.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace GPlatform::Renderer
{
    // Backend-neutral, frame-local description of one renderable entity.
    // This type owns copied scene values only; it never owns GPU resources.
    struct RenderItem final
    {
        Scene::EntityHandle entity{};
        std::array<float, 16> worldMatrix{
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f
        };
        std::string meshAssetGuid;
        Project::AssetReference meshAssetReference;
        std::string materialAssetGuid;
        Project::AssetReference materialAssetReference;
        Scene::RenderBounds worldBounds{};
        bool hasWorldBounds = false;
    };

    // Metadata is retained so downstream consumers can reject stale batches
    // without consulting or mutating the source World.
    struct RenderItemBatch final
    {
        std::uint64_t worldId = 0;
        std::uint64_t frame = 0;
        std::uint64_t journalCursor = 0;
        std::vector<RenderItem> items;
    };
}
