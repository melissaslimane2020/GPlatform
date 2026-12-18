#include "GPlatform/Renderer/D3D12Backend.hpp"

#include <dxgi1_6.h>

#include <cstring>
#include <utility>

namespace GPlatform::Renderer
{
    bool D3D12Backend::Initialize() noexcept
    {
        if (m_initialized)
            return CheckRenderThread();

        Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
        if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory))))
            return false;

        HRESULT deviceResult = E_FAIL;
        if (!m_forceWarp)
            deviceResult = D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0,
                IID_PPV_ARGS(&m_device));

        if (FAILED(deviceResult))
        {
            Microsoft::WRL::ComPtr<IDXGIAdapter> warpAdapter;
            if (FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warpAdapter))) ||
                FAILED(D3D12CreateDevice(warpAdapter.Get(), D3D_FEATURE_LEVEL_11_0,
                    IID_PPV_ARGS(&m_device))))
                return false;
        }

        D3D12_COMMAND_QUEUE_DESC queueDescription{};
        queueDescription.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        queueDescription.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
        queueDescription.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
        if (FAILED(m_device->CreateCommandQueue(&queueDescription, IID_PPV_ARGS(&m_queue))) ||
            FAILED(m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence))))
        {
            Shutdown();
            return false;
        }

        m_fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (m_fenceEvent == nullptr)
        {
            Shutdown();
            return false;
        }

        m_renderThread = std::this_thread::get_id();
        m_initialized = true;
        ++m_generation;
        return true;
    }

    bool D3D12Backend::CreateBuffer(const BackendBufferDesc& description,
        const void* initialData, BackendResourceHandle* output) noexcept
    {
        if (!IsReady() || output == nullptr || description.size == 0 ||
            description.size > static_cast<std::size_t>(UINT64_MAX))
            return false;

        D3D12_HEAP_PROPERTIES heapProperties{};
        heapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;
        heapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
        heapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
        heapProperties.CreationNodeMask = 1;
        heapProperties.VisibleNodeMask = 1;

        D3D12_RESOURCE_DESC resourceDescription{};
        resourceDescription.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        resourceDescription.Alignment = 0;
        resourceDescription.Width = static_cast<UINT64>(description.size);
        resourceDescription.Height = 1;
        resourceDescription.DepthOrArraySize = 1;
        resourceDescription.MipLevels = 1;
        resourceDescription.Format = DXGI_FORMAT_UNKNOWN;
        resourceDescription.SampleDesc.Count = 1;
        resourceDescription.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        resourceDescription.Flags = D3D12_RESOURCE_FLAG_NONE;

        BufferRecord record;
        if (FAILED(m_device->CreateCommittedResource(&heapProperties, D3D12_HEAP_FLAG_NONE,
            &resourceDescription, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
            IID_PPV_ARGS(&record.resource))))
            return false;

        D3D12_RANGE readRange{0, 0};
        if (FAILED(record.resource->Map(0, &readRange, &record.mapped)))
            return false;
        if (initialData != nullptr)
            std::memcpy(record.mapped, initialData, description.size);

        const std::uint64_t id = m_nextResourceId++;
        try
        {
            m_buffers.emplace(id, std::move(record));
        }
        catch (...)
        {
            ReleaseBuffer(record);
            return false;
        }
        *output = BackendResourceHandle{id, m_generation};
        return true;
    }

    bool D3D12Backend::RetireResource(BackendResourceHandle handle) noexcept
    {
        if (!IsReady() || !handle || handle.generation != m_generation)
            return false;
        const auto found = m_buffers.find(handle.id);
        if (found == m_buffers.end())
            return false;

        BufferRecord record = std::move(found->second);
        m_buffers.erase(found);
        if (m_lastSignaledValue == 0 || m_fence->GetCompletedValue() >= m_lastSignaledValue)
        {
            ReleaseBuffer(record);
            return true;
        }
        try
        {
            m_retired.push_back(RetiredBuffer{m_lastSignaledValue, std::move(record)});
        }
        catch (...)
        {
            // Keep the resource alive in the active map if retirement bookkeeping fails.
            m_buffers.emplace(handle.id, std::move(record));
            return false;
        }
        return true;
    }

    bool D3D12Backend::Submit() noexcept
    {
        if (!IsReady() || !SignalFence())
            return false;
        CollectRetired();
        return true;
    }

    bool D3D12Backend::Execute(ID3D12CommandList* const* commandLists, UINT count) noexcept
    {
        if (!IsReady() || (count != 0 && commandLists == nullptr))
            return false;
        if (count != 0)
            m_queue->ExecuteCommandLists(count, commandLists);
        return Submit();
    }

    bool D3D12Backend::SignalFence() noexcept
    {
        const std::uint64_t value = m_nextFenceValue++;
        if (FAILED(m_queue->Signal(m_fence.Get(), value)))
            return false;
        m_lastSignaledValue = value;
        return true;
    }

    bool D3D12Backend::WaitForFence(std::uint64_t value, std::uint32_t timeoutMilliseconds) noexcept
    {
        if (m_fence->GetCompletedValue() >= value)
            return true;
        if (FAILED(m_fence->SetEventOnCompletion(value, m_fenceEvent)))
            return false;
        return WaitForSingleObject(m_fenceEvent, timeoutMilliseconds) == WAIT_OBJECT_0;
    }

    bool D3D12Backend::WaitIdle(std::uint32_t timeoutMilliseconds) noexcept
    {
        if (!IsReady() || !CheckRenderThread() || !SignalFence())
            return false;
        const bool completed = WaitForFence(m_lastSignaledValue, timeoutMilliseconds);
        if (completed)
            CollectRetired();
        return completed;
    }

    void D3D12Backend::CollectRetired() noexcept
    {
        const std::uint64_t completedValue = m_fence ? m_fence->GetCompletedValue() : 0;
        while (!m_retired.empty() && m_retired.front().fenceValue <= completedValue)
        {
            ReleaseBuffer(m_retired.front().buffer);
            m_retired.pop_front();
        }
    }

    void D3D12Backend::ReleaseBuffer(BufferRecord& buffer) noexcept
    {
        if (buffer.resource && buffer.mapped != nullptr)
            buffer.resource->Unmap(0, nullptr);
        buffer.mapped = nullptr;
        buffer.resource.Reset();
    }

    void D3D12Backend::Shutdown() noexcept
    {
        if (m_initialized && CheckRenderThread())
            (void)WaitIdle(5000);
        for (auto& entry : m_buffers)
            ReleaseBuffer(entry.second);
        m_buffers.clear();
        for (auto& entry : m_retired)
            ReleaseBuffer(entry.buffer);
        m_retired.clear();
        m_queue.Reset();
        m_fence.Reset();
        m_device.Reset();
        if (m_fenceEvent != nullptr)
        {
            CloseHandle(m_fenceEvent);
            m_fenceEvent = nullptr;
        }
        m_initialized = false;
        m_renderThread = {};
        m_lastSignaledValue = 0;
        m_nextFenceValue = 1;
    }

    bool D3D12Backend::CheckRenderThread() const noexcept
    {
        return m_renderThread == std::this_thread::get_id();
    }

    bool D3D12Backend::IsReady() const noexcept
    {
        return m_initialized && m_device && m_queue && m_fence && m_fenceEvent != nullptr;
    }

    ID3D12Resource* D3D12Backend::GetBuffer(BackendResourceHandle handle) const noexcept
    {
        if (!IsReady() || handle.generation != m_generation)
            return nullptr;
        const auto found = m_buffers.find(handle.id);
        return found == m_buffers.end() ? nullptr : found->second.resource.Get();
    }
}
