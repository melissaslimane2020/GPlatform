#include "GPlatform/Scene/RenderSnapshot.hpp"

#include "GPlatform/Transform/TransformComponent.hpp"
#include "GPlatform/Transform/TransformSystem.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <utility>

namespace GPlatform::Scene
{
    bool RenderBounds::IsValid() const noexcept
    {
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            if (!std::isfinite(minimum[axis]) || !std::isfinite(maximum[axis]) ||
                minimum[axis] > maximum[axis])
                return false;
        }
        return true;
    }

    namespace
    {
        bool TransformBounds(const RenderBounds& local,
            const std::array<float, 16>& matrix, RenderBounds& world) noexcept
        {
            if (!local.IsValid()) return false;

            const float high = (std::numeric_limits<float>::max)();
            const float low = (std::numeric_limits<float>::lowest)();
            world.minimum = {high, high, high};
            world.maximum = {low, low, low};

            for (unsigned corner = 0; corner < 8; ++corner)
            {
                const float x = (corner & 1U) ? local.maximum[0] : local.minimum[0];
                const float y = (corner & 2U) ? local.maximum[1] : local.minimum[1];
                const float z = (corner & 4U) ? local.maximum[2] : local.minimum[2];

                const float transformedX = matrix[0] * x + matrix[1] * y + matrix[2] * z + matrix[3];
                const float transformedY = matrix[4] * x + matrix[5] * y + matrix[6] * z + matrix[7];
                const float transformedZ = matrix[8] * x + matrix[9] * y + matrix[10] * z + matrix[11];
                const float w = matrix[12] * x + matrix[13] * y + matrix[14] * z + matrix[15];
                if (!std::isfinite(transformedX) || !std::isfinite(transformedY) ||
                    !std::isfinite(transformedZ) || !std::isfinite(w) ||
                    std::abs(w) <= std::numeric_limits<float>::epsilon())
                    return false;

                const std::array<float, 3> point{
                    transformedX / w, transformedY / w, transformedZ / w
                };
                for (std::size_t axis = 0; axis < 3; ++axis)
                {
                    if (!std::isfinite(point[axis])) return false;
                    world.minimum[axis] = (std::min)(world.minimum[axis], point[axis]);
                    world.maximum[axis] = (std::max)(world.maximum[axis], point[axis]);
                }
            }
            return world.IsValid();
        }
    }

    std::shared_ptr<const RenderSnapshot> RenderSnapshotBuilder::Build(
        World& world,
        const Transform::TransformSystem& transforms,
        const std::uint64_t frame,
        BoundsProvider boundsProvider)
    {
        std::vector<RenderSnapshotItem> items;
        auto query = world.Query().With<ModelComponent>();
        items.reserve(query.Count());

        query.Each([&](const EntityId entityId)
        {
            const EntityHandle handle = world.GetHandle(entityId);
            const ModelComponent* model = world.GetComponent<ModelComponent>(handle);
            if (!handle || !model) return;

            RenderSnapshotItem item;
            item.entity = handle;
            item.meshAssetGuid = model->assetGuid;
            item.meshAssetReference = model->assetReference;

            const MaterialComponent* material = world.GetComponent<MaterialComponent>(handle);
            if (material)
            {
                item.materialAssetGuid = material->assetGuid;
                item.materialAssetReference = material->assetReference;
            }

            if (world.HasComponent<Transform::TransformComponent>(handle))
            {
                Transform::WorldTransform transform;
                if (!transforms.GetWorld(entityId, transform))
                    return; // Never publish a partially resolved hierarchy transform.
                std::copy(std::begin(transform.matrix), std::end(transform.matrix),
                    item.worldMatrix.begin());
            }

            if (boundsProvider)
            {
                const std::optional<RenderBounds> localBounds = boundsProvider(*model, material);
                if (localBounds && TransformBounds(*localBounds, item.worldMatrix, item.worldBounds))
                    item.hasWorldBounds = true;
            }

            items.push_back(std::move(item));
        });

        return std::shared_ptr<const RenderSnapshot>(
            new RenderSnapshot(world.GetWorldId(), frame, world.GetChangeCursor(), std::move(items)));
    }
}
