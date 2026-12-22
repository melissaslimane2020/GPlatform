#include "GPlatform/Renderer/FrustumCulling.hpp"

#include <cmath>
#include <iostream>
#include <limits>

namespace
{
    using namespace GPlatform::Renderer;
    using Bounds = GPlatform::Scene::RenderBounds;

    bool Near(const float left, const float right) noexcept
    {
        return std::abs(left - right) < 0.0001f;
    }

    RenderItem MakeItem(const std::uint64_t id, const Bounds& bounds)
    {
        RenderItem item;
        item.entity = {id, 1};
        item.worldBounds = bounds;
        item.hasWorldBounds = true;
        return item;
    }

    FrustumCulling::Matrix4 Identity()
    {
        return {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    }
}

int main()
{
    using namespace GPlatform::Renderer;
    const auto identity = Identity();

    RenderItemBatch input;
    input.worldId = 41;
    input.frame = 9;
    input.journalCursor = 17;
    input.items.push_back(MakeItem(1, {{-0.5f,-0.5f,0.2f},{0.5f,0.5f,0.8f}}));
    input.items.push_back(MakeItem(2, {{1.1f,-0.2f,0.2f},{1.4f,0.2f,0.8f}}));
    // Touching the right clip plane remains visible.
    input.items.push_back(MakeItem(3, {{0.9f,-0.2f,0.2f},{1.0f,0.2f,0.8f}}));
    // A box straddling the left plane must remain visible.
    input.items.push_back(MakeItem(4, {{-1.2f,-0.2f,0.2f},{-0.8f,0.2f,0.8f}}));
    input.items.push_back(RenderItem{}); // Bounds not ready: conservative keep.

    const auto visible = FrustumCulling::Cull(input, identity, identity);
    if (visible.items.size() != 4 || visible.items[0].entity.id != 1 ||
        visible.items[1].entity.id != 3 || visible.items[2].entity.id != 4 ||
        visible.items[3].hasWorldBounds)
        return 1;
    if (visible.worldId != 41 || visible.frame != 9 || visible.journalCursor != 17)
        return 2;
    if (input.items.size() != 5) return 3; // Filtering never mutates its source batch.

    // Local-to-world bounds include rotation, translation and non-uniform scale.
    FrustumCulling::Matrix4 transformedMatrix{
        0,-2,0,1.5f,
        3,0,0,0.0f,
        0,0,0.5f,0.25f,
        0,0,0,1
    };
    const auto transformed = FrustumCulling::TransformBounds(
        {{-1,-0.5f,-1},{1,0.5f,1}}, transformedMatrix);
    if (!transformed ||
        !Near(transformed->minimum[0], 0.5f) ||
        !Near(transformed->maximum[0], 2.5f) ||
        !Near(transformed->minimum[1], -3.0f) ||
        !Near(transformed->maximum[1], 3.0f) ||
        !Near(transformed->minimum[2], -0.25f) ||
        !Near(transformed->maximum[2], 0.75f))
        return 4;

    // A translated object whose transformed AABB is fully outside is rejected.
    RenderItemBatch transformedBatch;
    RenderItem transformedItem = MakeItem(5, *transformed);
    transformedBatch.items.push_back(transformedItem);
    const auto transformedVisible = FrustumCulling::Cull(transformedBatch, identity, identity);
    if (!transformedVisible.items.empty()) return 5;

    // Invalid camera matrices fail open rather than accidentally hiding a scene.
    auto invalidProjection = identity;
    invalidProjection[0] = std::numeric_limits<float>::quiet_NaN();
    const auto failOpen = FrustumCulling::Cull(input, identity, invalidProjection);
    if (failOpen.items.size() != input.items.size()) return 6;

    // Invalid or inverted bounds also fail open at the item boundary.
    RenderItemBatch invalidBoundsBatch;
    invalidBoundsBatch.items.push_back(MakeItem(6, {{2,0,0},{1,1,1}}));
    if (FrustumCulling::Cull(invalidBoundsBatch, identity, identity).items.size() != 1)
        return 7;

    // Level 5 visibility consumes Level 3's CPU broad-phase index directly.
    GPlatform::Scene::WorldSpatialIndex spatialIndex({10.0, 64, 64});
    const GPlatform::Scene::WorldSpatialBounds spatialBounds{
        {{-2.0, -2.0, -2.0}}, {{2.0, 2.0, 2.0}}
    };
    if (!spatialIndex.Upsert(77, {0, 0}, spatialBounds)) return 8;
    const auto spatialCandidates = FrustumCulling::QuerySpatialCandidates(
        spatialIndex, spatialBounds);
    if (spatialCandidates.size() != 1 || spatialCandidates.front().id != 77) return 9;

    std::cout << "Frustum culling and Level 3 spatial integration tests passed.\n";
    return 0;
}
