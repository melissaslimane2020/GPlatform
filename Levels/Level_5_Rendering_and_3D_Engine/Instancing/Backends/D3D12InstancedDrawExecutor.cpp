#include "GPlatform/Renderer/D3D12InstancedDrawExecutor.hpp"

#include <cstring>
#include <limits>
#include <utility>

namespace GPlatform::Renderer
{
    bool D3D12InstancedDrawExecutor::CreateInstanceBuffer(
        D3D12Backend& backend,
        std::span<const InstanceTransform> instances,
        BackendResourceHandle* output) noexcept
    {
        if (output) *output = {};
        if (!output || !backend.IsReady() || !backend.IsRenderThread() ||
            instances.empty() ||
            instances.size() > std::numeric_limits<UINT>::max() / sizeof(InstanceTransform))
            return false;

        const std::size_t bytes = instances.size() * sizeof(InstanceTransform);
        return backend.CreateBuffer(BackendBufferDesc{bytes}, instances.data(), output);
    }

    bool D3D12InstancedDrawExecutor::UpdateInstanceBuffer(
        D3D12Backend& backend,
        std::span<const InstanceTransform> instances,
        BackendResourceHandle buffer) noexcept
    {
        if (!backend.IsReady() || !backend.IsRenderThread() || !buffer ||
            instances.empty() ||
            instances.size() > std::numeric_limits<UINT>::max() / sizeof(InstanceTransform))
            return false;

        ID3D12Resource* resource = backend.GetBuffer(buffer);
        void* mapped = backend.MappedData(buffer);
        if (!resource || !mapped ||
            resource->GetDesc().Width < instances.size() * sizeof(InstanceTransform))
            return false;

        std::memcpy(mapped, instances.data(), instances.size() * sizeof(InstanceTransform));
        return true;
    }

    bool D3D12InstancedDrawExecutor::Draw(
        D3D12Backend& backend,
        ID3D12GraphicsCommandList* commandList,
        const InstancedDrawBatch& batch,
        BackendResourceHandle instanceBuffer,
        const BindGroup& bindGroup) noexcept
    {
        if (!backend.IsReady() || !backend.IsRenderThread() || !commandList ||
            !instanceBuffer || !bindGroup || batch.instanceBuffer.empty() || batch.groups.empty())
            return false;

        ID3D12Resource* resource = backend.GetBuffer(instanceBuffer);
        if (!resource ||
            resource->GetDesc().Width < batch.instanceBuffer.size() * sizeof(InstanceTransform) ||
            batch.instanceBuffer.size() > std::numeric_limits<UINT>::max() / sizeof(InstanceTransform))
            return false;

        D3D12_VERTEX_BUFFER_VIEW instanceView{};
        instanceView.BufferLocation = resource->GetGPUVirtualAddress();
        instanceView.SizeInBytes = static_cast<UINT>(
            batch.instanceBuffer.size() * sizeof(InstanceTransform));
        instanceView.StrideInBytes = static_cast<UINT>(sizeof(InstanceTransform));
        if (instanceView.BufferLocation == 0)
            return false;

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

            commandList->IASetVertexBuffers(1, 1, &instanceView);
            commandList->DrawIndexedInstanced(group.indexCount, group.instanceCount,
                group.firstIndex, 0, group.firstInstance);
        }
        return true;
    }
}
