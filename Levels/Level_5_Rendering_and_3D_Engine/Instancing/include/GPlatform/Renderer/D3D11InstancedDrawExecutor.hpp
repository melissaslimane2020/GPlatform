#pragma once

#include "GPlatform/Renderer/InstancedDrawBuilder.hpp"

#include <d3d11.h>
#include <wrl/client.h>

#include <functional>
#include <span>

namespace GPlatform::Renderer
{
    // Executes the groups produced by InstancedDrawBuilder on an existing
    // D3D11 immediate context. bindGroup must bind that group's pipeline,
    // mesh vertex/index buffers, input layout and material resources. Its
    // input layout must expose the 4x float4 world matrix as per-instance
    // data at input slot 1, with step rate 1.
    class D3D11InstancedDrawExecutor final
    {
    public:
        using BindGroup = std::function<bool(const InstancedDrawGroup&)>;

        [[nodiscard]] static bool CreateInstanceBuffer(
            ID3D11Device* device,
            std::span<const InstanceTransform> instances,
            Microsoft::WRL::ComPtr<ID3D11Buffer>* output) noexcept;

        [[nodiscard]] static bool UpdateInstanceBuffer(
            ID3D11DeviceContext* context,
            std::span<const InstanceTransform> instances,
            ID3D11Buffer* instanceBuffer) noexcept;

        [[nodiscard]] static bool Draw(
            ID3D11DeviceContext* context,
            const InstancedDrawBatch& batch,
            ID3D11Buffer* instanceBuffer,
            const BindGroup& bindGroup) noexcept;
    };
}
