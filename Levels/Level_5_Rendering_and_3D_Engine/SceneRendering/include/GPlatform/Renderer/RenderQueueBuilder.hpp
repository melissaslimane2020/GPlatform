#pragma once

#include "GPlatform/Renderer/RenderItem.hpp"

#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace GPlatform::Renderer
{
    // Per-item state resolved by the render front-end for this frame. cameraDepth
    // is a positive linear distance from the active camera, not clip-space depth.
    // The metadata array passed to Build must have exactly one entry per RenderItem.
    struct RenderQueueMetadata final
    {
        std::string pipelineKey;
        std::string materialKey;
        float cameraDepth = 0.0f;
        bool transparent = false;
    };

    // Indices refer to RenderItemBatch::items and keep the batch as the single
    // owner of render-item values. Opaque and transparent entries never overlap.
    struct RenderQueue final
    {
        std::vector<std::size_t> opaque;
        std::vector<std::size_t> transparent;
    };

    class RenderQueueBuilder final
    {
    public:
        // Opaque items are grouped by pipeline and material, then ordered
        // front-to-back. Transparent items are ordered back-to-front with a
        // stable sort, preserving source order for equal camera depths.
        // Invalid metadata (count mismatch, negative depth or non-finite depth) is rejected.
        [[nodiscard]] static RenderQueue Build(
            const RenderItemBatch& batch,
            std::span<const RenderQueueMetadata> metadata);
    };
}
