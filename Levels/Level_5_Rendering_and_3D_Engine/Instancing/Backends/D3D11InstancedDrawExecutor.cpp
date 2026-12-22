#include "GPlatform/Renderer/D3D11InstancedDrawExecutor.hpp"

#include <cstring>
#include <limits>
#include <utility>

namespace GPlatform::Renderer
{
    bool D3D11InstancedDrawExecutor::CreateInstanceBuffer(
        ID3D11Device* device,
        std::span<const InstanceTransform> instances,
        Microsoft::WRL::ComPtr<ID3D11Buffer>* output) noexcept
    {
        if (!device || !output || instances.empty() ||
            instances.size() > std::numeric_limits<UINT>::max() / sizeof(InstanceTransform))
            return false;

        D3D11_BUFFER_DESC description{};
        description.ByteWidth = static_cast<UINT>(instances.size() * sizeof(InstanceTransform));
        description.Usage = D3D11_USAGE_DYNAMIC;
        description.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        description.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

        Microsoft::WRL::ComPtr<ID3D11Buffer> replacement;
        if (FAILED(device->CreateBuffer(&description, nullptr, &replacement)))
            return false;
        if (!UpdateInstanceBuffer(nullptr, instances, replacement.Get()))
            return false;

        *output = std::move(replacement);
        return true;
    }

    bool D3D11InstancedDrawExecutor::UpdateInstanceBuffer(
        ID3D11DeviceContext* context,
        std::span<const InstanceTransform> instances,
        ID3D11Buffer* instanceBuffer) noexcept
    {
        if (!instanceBuffer || instances.empty() ||
            instances.size() > std::numeric_limits<UINT>::max() / sizeof(InstanceTransform))
            return false;

        // A null context is not a valid upload route. CreateInstanceBuffer uses
        // a temporary immediate context obtained from the device below.
        if (!context)
        {
            Microsoft::WRL::ComPtr<ID3D11Device> device;
            instanceBuffer->GetDevice(&device);
            if (!device) return false;
            Microsoft::WRL::ComPtr<ID3D11DeviceContext> immediate;
            device->GetImmediateContext(&immediate);
            if (!immediate) return false;
            return UpdateInstanceBuffer(immediate.Get(), instances, instanceBuffer);
        }

        D3D11_BUFFER_DESC description{};
        instanceBuffer->GetDesc(&description);
        const std::size_t requiredBytes = instances.size() * sizeof(InstanceTransform);
        if (description.Usage != D3D11_USAGE_DYNAMIC ||
            (description.CPUAccessFlags & D3D11_CPU_ACCESS_WRITE) == 0 ||
            (description.BindFlags & D3D11_BIND_VERTEX_BUFFER) == 0 ||
            requiredBytes > description.ByteWidth)
            return false;

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(instanceBuffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
            return false;
        std::memcpy(mapped.pData, instances.data(), requiredBytes);
        context->Unmap(instanceBuffer, 0);
        return true;
    }

    bool D3D11InstancedDrawExecutor::Draw(
        ID3D11DeviceContext* context,
        const InstancedDrawBatch& batch,
        ID3D11Buffer* instanceBuffer,
        const BindGroup& bindGroup) noexcept
    {
        if (!context || !instanceBuffer || !bindGroup ||
            batch.instanceBuffer.empty() || batch.groups.empty())
            return false;

        D3D11_BUFFER_DESC description{};
        instanceBuffer->GetDesc(&description);
        const std::size_t requiredBytes = batch.instanceBuffer.size() * sizeof(InstanceTransform);
        if (description.ByteWidth < requiredBytes ||
            description.Usage != D3D11_USAGE_DYNAMIC ||
            (description.BindFlags & D3D11_BIND_VERTEX_BUFFER) == 0)
            return false;

        const UINT stride = static_cast<UINT>(sizeof(InstanceTransform));
        const UINT offset = 0;
        for (const InstancedDrawGroup& group : batch.groups)
        {
            if (group.indexCount == 0 || group.instanceCount == 0 ||
                group.firstInstance > batch.instanceBuffer.size() ||
                group.instanceCount > batch.instanceBuffer.size() - group.firstInstance)
                return false;

            try
            {
                if (!bindGroup(group))
                    return false;
            }
            catch (...)
            {
                return false;
            }

            context->IASetVertexBuffers(1, 1, &instanceBuffer, &stride, &offset);
            context->DrawIndexedInstanced(group.indexCount, group.instanceCount,
                group.firstIndex, 0, group.firstInstance);
        }
        return true;
    }
}
