#include "GPlatform/Renderer/RenderQueueBuilder.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace GPlatform::Renderer
{
    RenderQueue RenderQueueBuilder::Build(
        const RenderItemBatch& batch,
        const std::span<const RenderQueueMetadata> metadata)
    {
        if (metadata.size() != batch.items.size())
        {
            throw std::invalid_argument(
                "Render queue metadata must contain exactly one entry per render item.");
        }

        RenderQueue queue;
        queue.opaque.reserve(batch.items.size());
        queue.transparent.reserve(batch.items.size());

        for (std::size_t index = 0; index < metadata.size(); ++index)
        {
            const float depth = metadata[index].cameraDepth;
            if (!std::isfinite(depth) || depth < 0.0f)
            {
                throw std::invalid_argument(
                    "Render queue camera depth must be finite and non-negative for every item.");
            }

            if (metadata[index].transparent)
            {
                queue.transparent.push_back(index);
            }
            else
            {
                queue.opaque.push_back(index);
            }
        }

        // Opaque draws benefit from minimizing pipeline/material changes.
        // Depth is the final key so nearby objects within a state group are
        // submitted first, improving early depth rejection.
        std::stable_sort(queue.opaque.begin(), queue.opaque.end(),
            [&metadata](const std::size_t left, const std::size_t right)
            {
                const RenderQueueMetadata& a = metadata[left];
                const RenderQueueMetadata& b = metadata[right];

                if (a.pipelineKey != b.pipelineKey)
                    return a.pipelineKey < b.pipelineKey;
                if (a.materialKey != b.materialKey)
                    return a.materialKey < b.materialKey;
                return a.cameraDepth < b.cameraDepth;
            });

        // Blended geometry must be composited far-to-near. Do not group these
        // items by pipeline or material: doing so can change alpha composition.
        // stable_sort keeps the original submission order for equal depths.
        std::stable_sort(queue.transparent.begin(), queue.transparent.end(),
            [&metadata](const std::size_t left, const std::size_t right)
            {
                return metadata[left].cameraDepth > metadata[right].cameraDepth;
            });

        return queue;
    }
}
