#pragma once

#include "GPlatform/Renderer/RenderItem.hpp"
#include "GPlatform/Scene/WorldSpatialIndex.hpp"

#include <array>
#include <optional>\n#include <vector>

namespace GPlatform::Renderer
{
    // CPU-side, backend-neutral view-frustum culling. Matrices use the same
    // row-major, column-vector convention as Scene::RenderSnapshot.
    class FrustumCulling final
    {
    public:
        using Matrix4 = std::array<float, 16>;

        // CPU broad-phase candidates from Level 3. Feed the returned regions\n        // into scene visibility/frustum processing; no graphics API is involved.\n        [[nodiscard]] static std::vector<Scene::WorldSpatialEntry> QuerySpatialCandidates(\n            const Scene::WorldSpatialIndex& index,\n            const Scene::WorldSpatialBounds& viewBounds);

        // Converts a mesh-local AABB to a conservative world-space AABB by
        // transforming all eight corners. Returns nullopt for invalid input.
        [[nodiscard]] static std::optional<Scene::RenderBounds> TransformBounds(
            const Scene::RenderBounds& localBounds,
            const Matrix4& worldMatrix) noexcept;

        // Returns a value batch containing only visible items. Items with
        // missing/invalid bounds are retained (fail-open) to avoid false
        // negatives while assets are loading or bounds are unavailable.
        // Invalid camera matrices also fail open and preserve the whole batch.
        [[nodiscard]] static RenderItemBatch Cull(
            const RenderItemBatch& batch,
            const Matrix4& view,
            const Matrix4& projection);
    };
}
