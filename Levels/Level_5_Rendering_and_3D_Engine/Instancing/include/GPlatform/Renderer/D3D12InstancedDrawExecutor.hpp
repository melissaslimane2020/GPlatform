#pragma once

#include "GPlatform/Renderer/InstancedDrawBuilder.hpp"
#include "GPlatform/Renderer/D3D12Backend.hpp"

#include <functional>
#include <span>

namespace GPlatform::Renderer
{
    // D3D12 adapter for the shared instance payload. The caller binds each
    // group's PSO, root signature, mesh/index views and material descriptors.
    class D3D12InstancedDrawExecutor final
    {
    public:
        using BindGroup = std::function<bool(const InstancedDrawGroup&)>;

        [[nodiscard]] static bool CreateInstanceBuffer(
            D3D12Backend& backend,
            std::span<const InstanceTransform> instances,
            BackendResourceHandle* output) noexcept;

        [[nodiscard]] static bool UpdateInstanceBuffer(
            D3D12Backend& backend,
            std::span<const InstanceTransform> instances,
            BackendResourceHandle buffer) noexcept;

        [[nodiscard]] static bool Draw(
            D3D12Backend& backend,
            ID3D12GraphicsCommandList* commandList,
            const InstancedDrawBatch& batch,
            BackendResourceHandle instanceBuffer,
            const BindGroup& bindGroup) noexcept;
    };
}
