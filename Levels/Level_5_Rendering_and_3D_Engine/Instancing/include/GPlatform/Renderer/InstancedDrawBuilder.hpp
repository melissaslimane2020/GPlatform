#pragma once

#include "GPlatform/Renderer/RenderItem.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace GPlatform::Renderer
{
    // GPU vertex-stream payload. The four float4 rows/columns are deliberately
    // represented as 16-byte-aligned data so D3D, GLES and Vulkan upload paths
    // can consume the same 64-byte instance record without CPU-side repacking.
    struct alignas(16) InstanceTransform final
    {
        std::array<float, 16> worldMatrix{
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f
        };
    };
    static_assert(sizeof(InstanceTransform) == 64);
    static_assert(alignof(InstanceTransform) == 16);

    // All state that must be identical for one indexed instanced draw.
    // Material grouping is explicit: a draw never mixes material bindings.
    struct InstancedDrawMetadata final
    {
        std::string pipelineKey;
        std::string meshKey;
        std::string materialKey;
        std::uint32_t firstIndex = 0;
        std::uint32_t indexCount = 0;
    };

    struct InstancedDrawGroup final
    {
        std::string pipelineKey;
        std::string meshKey;
        std::string materialKey;
        std::uint32_t firstIndex = 0;
        std::uint32_t indexCount = 0;
        std::uint32_t firstInstance = 0;
        std::uint32_t instanceCount = 0;
    };

    // One frame-local, tightly packed instance buffer plus draw ranges into it.
    // sourceItemIndices preserves the mapping back to RenderItemBatch::items.
    struct InstancedDrawBatch final
    {
        std::uint64_t worldId = 0;
        std::uint64_t frame = 0;
        std::uint64_t journalCursor = 0;
        std::vector<InstanceTransform> instanceBuffer;
        std::vector<std::size_t> sourceItemIndices;
        std::vector<InstancedDrawGroup> groups;
    };

    class InstancedDrawBuilder final
    {
    public:
        // Builds deterministic groups by pipeline, mesh, material and index
        // range. All instances in a group share those bindings. Every input
        // item appears exactly once. Invalid keys, ranges, matrices, count
        // mismatches and 32-bit GPU draw-range overflow are rejected.
        [[nodiscard]] static InstancedDrawBatch Build(
            const RenderItemBatch& batch,
            std::span<const InstancedDrawMetadata> metadata);
    };
}
