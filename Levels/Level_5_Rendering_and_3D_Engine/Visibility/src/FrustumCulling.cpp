#include "GPlatform/Renderer/FrustumCulling.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace GPlatform::Renderer
{
    namespace
    {
        struct Plane
        {
            float x = 0.0f;
            float y = 0.0f;
            float z = 0.0f;
            float d = 0.0f;
        };

        using Matrix = FrustumCulling::Matrix4;

        bool IsFinite(const float value) noexcept
        {
            return std::isfinite(value);
        }

        bool IsValidBounds(const Scene::RenderBounds& bounds) noexcept
        {
            for (std::size_t axis = 0; axis < 3; ++axis)
            {
                if (!IsFinite(bounds.minimum[axis]) ||
                    !IsFinite(bounds.maximum[axis]) ||
                    bounds.minimum[axis] > bounds.maximum[axis])
                    return false;
            }
            return true;
        }

        Matrix Multiply(const Matrix& left, const Matrix& right) noexcept
        {
            Matrix result{};
            for (std::size_t row = 0; row < 4; ++row)
                for (std::size_t column = 0; column < 4; ++column)
                    for (std::size_t k = 0; k < 4; ++k)
                        result[row * 4 + column] +=
                            left[row * 4 + k] * right[k * 4 + column];
            return result;
        }

        bool NormalizePlane(Plane& plane) noexcept
        {
            const float lengthSquared = plane.x * plane.x +
                plane.y * plane.y + plane.z * plane.z;
            if (!IsFinite(lengthSquared) || lengthSquared <= 1.0e-12f ||
                !IsFinite(plane.d))
                return false;
            const float inverseLength = 1.0f / std::sqrt(lengthSquared);
            plane.x *= inverseLength;
            plane.y *= inverseLength;
            plane.z *= inverseLength;
            plane.d *= inverseLength;
            return IsFinite(plane.x) && IsFinite(plane.y) &&
                IsFinite(plane.z) && IsFinite(plane.d);
        }

        bool ExtractPlanes(const Matrix& view, const Matrix& projection,
            std::array<Plane, 6>& planes) noexcept
        {
            for (const float value : view)
                if (!IsFinite(value)) return false;
            for (const float value : projection)
                if (!IsFinite(value)) return false;

            // Direct3D clip depth is 0..w. The near plane is therefore row 2,
            // while the far plane is row 3 - row 2. Side planes use row 3 +/- row.
            const Matrix clip = Multiply(projection, view);
            const auto row = [&clip](const float sign,
                const std::size_t other) noexcept
            {
                return Plane{
                    clip[12] + sign * clip[other],
                    clip[13] + sign * clip[other + 1],
                    clip[14] + sign * clip[other + 2],
                    clip[15] + sign * clip[other + 3]
                };
            };

            planes[0] = row(1.0f, 0);  // left
            planes[1] = row(-1.0f, 0); // right
            planes[2] = row(1.0f, 4);  // bottom
            planes[3] = row(-1.0f, 4); // top
            planes[4] = {clip[8], clip[9], clip[10], clip[11]}; // near
            planes[5] = row(-1.0f, 8); // far

            for (auto& plane : planes)
                if (!NormalizePlane(plane)) return false;
            return true;
        }

        bool Intersects(const Scene::RenderBounds& bounds,
            const std::array<Plane, 6>& planes) noexcept
        {
            if (!IsValidBounds(bounds)) return true;
            for (const Plane& plane : planes)
            {
                // Positive support vertex maximizes the plane equation. If it
                // is behind a plane, the entire AABB is outside that half-space.
                const float x = plane.x >= 0.0f
                    ? bounds.maximum[0] : bounds.minimum[0];
                const float y = plane.y >= 0.0f
                    ? bounds.maximum[1] : bounds.minimum[1];
                const float z = plane.z >= 0.0f
                    ? bounds.maximum[2] : bounds.minimum[2];
                const float distance = plane.x * x + plane.y * y +
                    plane.z * z + plane.d;
                if (!IsFinite(distance)) return true; // Arithmetic overflow must fail open.
                if (distance < 0.0f) return false;
            }
            return true;
        }
    }

    std::vector<Scene::WorldSpatialEntry> FrustumCulling::QuerySpatialCandidates(
        const Scene::WorldSpatialIndex& index,
        const Scene::WorldSpatialBounds& viewBounds)
    {
        return index.Query(viewBounds);
    }

    std::optional<Scene::RenderBounds> FrustumCulling::TransformBounds(
        const Scene::RenderBounds& localBounds,
        const Matrix4& worldMatrix) noexcept
    {
        if (!IsValidBounds(localBounds)) return std::nullopt;
        for (const float value : worldMatrix)
            if (!IsFinite(value)) return std::nullopt;

        Scene::RenderBounds worldBounds;
        worldBounds.minimum.fill((std::numeric_limits<float>::max)());
        worldBounds.maximum.fill((std::numeric_limits<float>::lowest)());

        for (unsigned corner = 0; corner < 8; ++corner)
        {
            const float x = (corner & 1U) ? localBounds.maximum[0] : localBounds.minimum[0];
            const float y = (corner & 2U) ? localBounds.maximum[1] : localBounds.minimum[1];
            const float z = (corner & 4U) ? localBounds.maximum[2] : localBounds.minimum[2];
            const float transformed[3] = {
                worldMatrix[0] * x + worldMatrix[1] * y + worldMatrix[2] * z + worldMatrix[3],
                worldMatrix[4] * x + worldMatrix[5] * y + worldMatrix[6] * z + worldMatrix[7],
                worldMatrix[8] * x + worldMatrix[9] * y + worldMatrix[10] * z + worldMatrix[11]
            };
            for (std::size_t axis = 0; axis < 3; ++axis)
            {
                if (!IsFinite(transformed[axis])) return std::nullopt;
                worldBounds.minimum[axis] = (std::min)(worldBounds.minimum[axis], transformed[axis]);
                worldBounds.maximum[axis] = (std::max)(worldBounds.maximum[axis], transformed[axis]);
            }
        }
        return worldBounds;
    }

    RenderItemBatch FrustumCulling::Cull(const RenderItemBatch& batch,
        const Matrix4& view, const Matrix4& projection)
    {
        RenderItemBatch visible;
        visible.worldId = batch.worldId;
        visible.frame = batch.frame;
        visible.journalCursor = batch.journalCursor;

        std::array<Plane, 6> planes{};
        if (!ExtractPlanes(view, projection, planes))
        {
            visible.items = batch.items;
            return visible;
        }

        visible.items.reserve(batch.items.size());
        for (const RenderItem& item : batch.items)
        {
            // Unknown bounds must never cause an object to disappear. Valid
            // bounds are already world-space values produced by the snapshot.
            if (!item.hasWorldBounds || !IsValidBounds(item.worldBounds) ||
                Intersects(item.worldBounds, planes))
                visible.items.push_back(item);
        }
        return visible;
    }
}
