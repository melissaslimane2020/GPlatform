#include "GPlatform/Renderer/InstancedDrawBuilder.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace GPlatform::Renderer
{
    namespace
    {
        using GroupKey = std::tuple<std::string, std::string, std::string,
            std::uint32_t, std::uint32_t>;

        struct PendingGroup final
        {
            InstancedDrawMetadata metadata;
            std::vector<InstanceTransform> transforms;
            std::vector<std::size_t> sourceIndices;
        };

        [[nodiscard]] bool IsFinite(const std::array<float, 16>& matrix) noexcept
        {
            return std::all_of(matrix.begin(), matrix.end(),
                [](float value) { return std::isfinite(value); });
        }

        void Validate(const RenderItemBatch& batch,
            std::span<const InstancedDrawMetadata> metadata)
        {
            if (metadata.size() != batch.items.size())
                throw std::invalid_argument("Instanced draw metadata must match the render item count.");

            if (batch.items.size() > std::numeric_limits<std::uint32_t>::max())
                throw std::length_error("Instanced draw batch exceeds the 32-bit GPU instance range.");

            for (std::size_t index = 0; index < metadata.size(); ++index)
            {
                const auto& entry = metadata[index];
                if (entry.pipelineKey.empty() || entry.meshKey.empty() || entry.materialKey.empty())
                    throw std::invalid_argument("Instanced draw keys must not be empty.");
                if (entry.indexCount == 0)
                    throw std::invalid_argument("Instanced draw index count must be non-zero.");
                if (entry.firstIndex > std::numeric_limits<std::uint32_t>::max() - entry.indexCount)
                    throw std::length_error("Instanced draw index range overflows 32 bits.");
                if (!IsFinite(batch.items[index].worldMatrix))
                    throw std::invalid_argument("Instance world transform contains a non-finite value.");
            }
        }
    }

    InstancedDrawBatch InstancedDrawBuilder::Build(
        const RenderItemBatch& batch,
        std::span<const InstancedDrawMetadata> metadata)
    {
        Validate(batch, metadata);

        InstancedDrawBatch result;
        result.worldId = batch.worldId;
        result.frame = batch.frame;
        result.journalCursor = batch.journalCursor;
        if (batch.items.empty())
            return result;

        std::map<GroupKey, PendingGroup> grouped;
        for (std::size_t index = 0; index < batch.items.size(); ++index)
        {
            const auto& draw = metadata[index];
            GroupKey key{draw.pipelineKey, draw.meshKey, draw.materialKey,
                draw.firstIndex, draw.indexCount};
            auto [it, inserted] = grouped.try_emplace(key);
            if (inserted)
                it->second.metadata = draw;

            InstanceTransform transform;
            transform.worldMatrix = batch.items[index].worldMatrix;
            it->second.transforms.push_back(std::move(transform));
            it->second.sourceIndices.push_back(index);
        }

        std::size_t totalInstances = 0;
        for (const auto& [key, group] : grouped)
        {
            (void)key;
            totalInstances += group.transforms.size();
        }
        if (totalInstances > std::numeric_limits<std::uint32_t>::max())
            throw std::length_error("Instanced draw batch exceeds the 32-bit GPU instance range.");

        result.instanceBuffer.reserve(totalInstances);
        result.sourceItemIndices.reserve(totalInstances);
        result.groups.reserve(grouped.size());

        for (auto& [key, pending] : grouped)
        {
            (void)key;
            const auto offset = result.instanceBuffer.size();
            const auto count = pending.transforms.size();
            if (offset > std::numeric_limits<std::uint32_t>::max() ||
                count > std::numeric_limits<std::uint32_t>::max() - offset)
                throw std::length_error("Instanced draw group range overflows 32 bits.");

            InstancedDrawGroup group;
            group.pipelineKey = pending.metadata.pipelineKey;
            group.meshKey = pending.metadata.meshKey;
            group.materialKey = pending.metadata.materialKey;
            group.firstIndex = pending.metadata.firstIndex;
            group.indexCount = pending.metadata.indexCount;
            group.firstInstance = static_cast<std::uint32_t>(offset);
            group.instanceCount = static_cast<std::uint32_t>(count);

            result.instanceBuffer.insert(result.instanceBuffer.end(),
                pending.transforms.begin(), pending.transforms.end());
            result.sourceItemIndices.insert(result.sourceItemIndices.end(),
                pending.sourceIndices.begin(), pending.sourceIndices.end());
            result.groups.push_back(std::move(group));
        }

        return result;
    }
}
