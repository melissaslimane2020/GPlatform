#include "GPlatform/Renderer/D3D12Backend.hpp"
#include <dxgi1_6.h>
#include <chrono>
#include <cstring>
#include <limits>
#include <utility>

namespace GPlatform::Renderer {
bool D3D12Backend::Initialize() noexcept {
    if (m_initialized) return CheckRenderThread();
    m_deviceFailureReason = S_OK;
    Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)))) return false;
    if (m_forceWarp) {
        Microsoft::WRL::ComPtr<IDXGIAdapter> warp;
        if (FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) ||
            FAILED(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&m_device)))) return false;
    } else if (FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&m_device)))) {
        return false; // Never silently replace a requested hardware device with WARP.
    }
    D3D12_COMMAND_QUEUE_DESC q{};
    q.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    q.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
    if (FAILED(m_device->CreateCommandQueue(&q, IID_PPV_ARGS(&m_queue))) ||
        FAILED(m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence)))) { Shutdown(); return false; }
    m_fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!m_fenceEvent) { Shutdown(); return false; }
    m_renderThread = std::this_thread::get_id();
    m_initialized = true;
    ++m_generation;
    return true;
}

bool D3D12Backend::CreateBuffer(const BackendBufferDesc& d, const void* initialData, BackendResourceHandle* output) noexcept {
    if (!IsReady() || !CheckRenderThread() || !output || d.size == 0) return false;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_UPLOAD; heap.CreationNodeMask = 1; heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; desc.Width = static_cast<UINT64>(d.size);
    desc.Height = 1; desc.DepthOrArraySize = 1; desc.MipLevels = 1; desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.SampleDesc.Count = 1; desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    BufferRecord record;
    if (FAILED(m_device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
        D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&record.resource)))) return false;
    D3D12_RANGE readRange{0, 0};
    if (FAILED(record.resource->Map(0, &readRange, &record.mapped))) return false;
    if (initialData) std::memcpy(record.mapped, initialData, d.size);
    if (m_nextResourceId == 0) { ReleaseBuffer(record); return false; }
    const auto id = m_nextResourceId++;
    try {
        auto inserted = m_buffers.try_emplace(id);
        if (!inserted.second) { ReleaseBuffer(record); return false; }
        inserted.first->second = std::move(record);
    } catch (...) { ReleaseBuffer(record); return false; }
    *output = {id, m_generation};
    return true;
}

bool D3D12Backend::CreateTexture(const D3D12TextureDesc& d, BackendResourceHandle* output) noexcept {
    if (!IsReady() || !CheckRenderThread() || !output || d.width == 0 || d.height == 0 ||
        d.arraySize == 0 || d.mipLevels == 0 || d.format == DXGI_FORMAT_UNKNOWN) return false;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT; heap.CreationNodeMask = 1; heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = d.width; desc.Height = d.height; desc.DepthOrArraySize = d.arraySize;
    desc.MipLevels = d.mipLevels; desc.Format = d.format; desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN; desc.Flags = d.flags;
    TextureRecord record;
    if (FAILED(m_device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
        d.initialState, nullptr, IID_PPV_ARGS(&record.resource)))) return false;
    if (m_nextResourceId == 0) return false;
    const auto id = m_nextResourceId++;
    try { if (!m_textures.emplace(id, std::move(record)).second) return false; }
    catch (...) { return false; }
    *output = {id, m_generation};
    return true;
}

bool D3D12Backend::CreateDescriptorHeap(const D3D12DescriptorHeapDesc& d, BackendResourceHandle* output) noexcept {
    if (!IsReady() || !CheckRenderThread() || !output || d.descriptorCount == 0 ||
        (d.shaderVisible && d.type != D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV &&
         d.type != D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER)) return false;
    D3D12_DESCRIPTOR_HEAP_DESC desc{};
    desc.Type = d.type; desc.NumDescriptors = d.descriptorCount;
    desc.Flags = d.shaderVisible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    HeapRecord record;
    record.type = d.type; record.count = d.descriptorCount; record.shaderVisible = d.shaderVisible;
    if (FAILED(m_device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&record.heap)))) return false;
    record.increment = m_device->GetDescriptorHandleIncrementSize(d.type);
    if (m_nextResourceId == 0) return false;
    const auto id = m_nextResourceId++;
    try { if (!m_descriptorHeaps.emplace(id, std::move(record)).second) return false; }
    catch (...) { return false; }
    *output = {id, m_generation};
    return true;
}

bool D3D12Backend::GetDescriptor(BackendResourceHandle h, std::uint32_t index, D3D12Descriptor* out) const noexcept {
    if (!IsReady() || !CheckRenderThread() || !out || h.generation != m_generation) return false;
    const auto it = m_descriptorHeaps.find(h.id);
    if (it == m_descriptorHeaps.end() || it->second.retired || index >= it->second.count) return false;
    const auto& heap = it->second;
    D3D12Descriptor value{};
    value.index = index;
    value.cpu = heap.heap->GetCPUDescriptorHandleForHeapStart();
    value.cpu.ptr += static_cast<SIZE_T>(index) * heap.increment;
    if (heap.shaderVisible) {
        value.gpu = heap.heap->GetGPUDescriptorHandleForHeapStart();
        value.gpu.ptr += static_cast<UINT64>(index) * heap.increment;
    }
    *out = value;
    return true;
}

bool D3D12Backend::CreateShaderResourceView(BackendResourceHandle texture, BackendResourceHandle heap, std::uint32_t index, const D3D12_SHADER_RESOURCE_VIEW_DESC* desc) noexcept {
    if (!GetTexture(texture) || !GetNativeDescriptorHeap(heap)) return false;
    const auto it = m_descriptorHeaps.find(heap.id);
    D3D12Descriptor slot{};
    if (it == m_descriptorHeaps.end() || it->second.type != D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV || !GetDescriptor(heap, index, &slot)) return false;
    m_device->CreateShaderResourceView(GetTexture(texture), desc, slot.cpu); return true;
}
bool D3D12Backend::CreateUnorderedAccessView(BackendResourceHandle texture, BackendResourceHandle heap, std::uint32_t index, const D3D12_UNORDERED_ACCESS_VIEW_DESC* desc) noexcept {
    if (!GetTexture(texture) || !GetNativeDescriptorHeap(heap)) return false;
    const auto it = m_descriptorHeaps.find(heap.id);
    D3D12Descriptor slot{};
    if (it == m_descriptorHeaps.end() || it->second.type != D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV || !GetDescriptor(heap, index, &slot)) return false;
    m_device->CreateUnorderedAccessView(GetTexture(texture), nullptr, desc, slot.cpu); return true;
}
bool D3D12Backend::CreateRenderTargetView(BackendResourceHandle texture, BackendResourceHandle heap, std::uint32_t index, const D3D12_RENDER_TARGET_VIEW_DESC* desc) noexcept {
    if (!GetTexture(texture) || !GetNativeDescriptorHeap(heap)) return false;
    const auto it = m_descriptorHeaps.find(heap.id);
    D3D12Descriptor slot{};
    if (it == m_descriptorHeaps.end() || it->second.type != D3D12_DESCRIPTOR_HEAP_TYPE_RTV || !GetDescriptor(heap, index, &slot)) return false;
    m_device->CreateRenderTargetView(GetTexture(texture), desc, slot.cpu); return true;
}
bool D3D12Backend::CreateDepthStencilView(BackendResourceHandle texture, BackendResourceHandle heap, std::uint32_t index, const D3D12_DEPTH_STENCIL_VIEW_DESC* desc) noexcept {
    if (!GetTexture(texture) || !GetNativeDescriptorHeap(heap)) return false;
    const auto it = m_descriptorHeaps.find(heap.id);
    D3D12Descriptor slot{};
    if (it == m_descriptorHeaps.end() || it->second.type != D3D12_DESCRIPTOR_HEAP_TYPE_DSV || !GetDescriptor(heap, index, &slot)) return false;
    m_device->CreateDepthStencilView(GetTexture(texture), desc, slot.cpu); return true;
}
bool D3D12Backend::CreateSampler(BackendResourceHandle heap, std::uint32_t index, const D3D12_SAMPLER_DESC& desc) noexcept {
    if (!IsReady() || !CheckRenderThread()) return false;
    const auto it = m_descriptorHeaps.find(heap.id);
    D3D12Descriptor slot{};
    if (it == m_descriptorHeaps.end() || heap.generation != m_generation ||
        it->second.type != D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER || !GetDescriptor(heap, index, &slot)) return false;
    m_device->CreateSampler(&desc, slot.cpu); return true;
}

bool D3D12Backend::TransitionResource(ID3D12GraphicsCommandList* list, BackendResourceHandle h,
    D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after, UINT subresource) const noexcept {
    if (!IsReady() || !CheckRenderThread() || !list || before == after || h.generation != m_generation) return false;
    // CreateBuffer currently allocates upload-heap resources, which must remain in
    // GENERIC_READ and cannot legally participate in transition barriers.
    ID3D12Resource* resource = GetTexture(h);
    if (!resource) return false;
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrier.Transition.pResource = resource;
    barrier.Transition.Subresource = subresource;
    barrier.Transition.StateBefore = before;
    barrier.Transition.StateAfter = after;
    list->ResourceBarrier(1, &barrier);
    return true;
}

bool D3D12Backend::CreateGraphicsPipeline(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc,
    Microsoft::WRL::ComPtr<ID3D12PipelineState>* output) noexcept {
    if (!IsReady() || !CheckRenderThread() || !output) return false;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline;
    if (FAILED(m_device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipeline)))) return false;
    *output = std::move(pipeline); return true;
}
bool D3D12Backend::CreateComputePipeline(const D3D12_COMPUTE_PIPELINE_STATE_DESC& desc,
    Microsoft::WRL::ComPtr<ID3D12PipelineState>* output) noexcept {
    if (!IsReady() || !CheckRenderThread() || !output) return false;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline;
    if (FAILED(m_device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pipeline)))) return false;
    *output = std::move(pipeline); return true;
}

void* D3D12Backend::NativeResource(BackendResourceHandle h) const noexcept {
    if (auto* buffer = GetBuffer(h)) return buffer;
    return GetTexture(h);
}
bool D3D12Backend::RetireResource(BackendResourceHandle h) noexcept {
    if (!IsReady() || !CheckRenderThread() || !h || h.generation != m_generation) return false;
    const auto retireValue = m_lastSignaledValue;
    if (auto it = m_buffers.find(h.id); it != m_buffers.end()) {
        if (it->second.retired) return false;
        if (retireValue == 0 || m_fence->GetCompletedValue() >= retireValue) {
            ReleaseBuffer(it->second); m_buffers.erase(it);
        } else { it->second.retireFenceValue = retireValue; it->second.retired = true; }
        return true;
    }
    if (auto it = m_textures.find(h.id); it != m_textures.end()) {
        if (it->second.retired) return false;
        if (retireValue == 0 || m_fence->GetCompletedValue() >= retireValue) m_textures.erase(it);
        else { it->second.retireFenceValue = retireValue; it->second.retired = true; }
        return true;
    }
    if (auto it = m_descriptorHeaps.find(h.id); it != m_descriptorHeaps.end()) {
        if (it->second.retired) return false;
        if (retireValue == 0 || m_fence->GetCompletedValue() >= retireValue) m_descriptorHeaps.erase(it);
        else { it->second.retireFenceValue = retireValue; it->second.retired = true; }
        return true;
    }
    return false;
}
bool D3D12Backend::Submit() noexcept {
    if (!IsReady() || !CheckRenderThread() || !SignalFence()) return false;
    CollectRetired(); return true;
}
bool D3D12Backend::Execute(ID3D12CommandList* const* lists, UINT count) noexcept {
    if (!IsReady() || !CheckRenderThread() || (count && !lists)) return false;
    if (count) m_queue->ExecuteCommandLists(count, lists);
    return Submit();
}
bool D3D12Backend::SignalFence() noexcept {
    const auto value = m_nextFenceValue++;
    const HRESULT hr = m_queue->Signal(m_fence.Get(), value);
    if (FAILED(hr)) { m_deviceFailureReason = m_device ? m_device->GetDeviceRemovedReason() : hr; return false; }
    m_lastSignaledValue = value; return true;
}
bool D3D12Backend::WaitForFence(std::uint64_t value, std::uint32_t timeout) noexcept {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout);
    while (true) {
        const auto completed = m_fence->GetCompletedValue();
        if (completed == (std::numeric_limits<std::uint64_t>::max)()) {
            m_deviceFailureReason = m_device ? m_device->GetDeviceRemovedReason() : DXGI_ERROR_DEVICE_REMOVED;
            return false;
        }
        if (completed >= value) return true;
        if (FAILED(m_fence->SetEventOnCompletion(value, m_fenceEvent))) {
            m_deviceFailureReason = m_device ? m_device->GetDeviceRemovedReason() : E_FAIL;
            return false;
        }
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) return false;
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
        const DWORD wait = static_cast<DWORD>(remaining > static_cast<long long>((std::numeric_limits<DWORD>::max)())
            ? (std::numeric_limits<DWORD>::max)() : remaining);
        if (WaitForSingleObject(m_fenceEvent, wait) != WAIT_OBJECT_0) return false;
    }
}
bool D3D12Backend::WaitIdle(std::uint32_t timeout) noexcept {
    if (!IsReady() || !CheckRenderThread() || !SignalFence()) return false;
    const bool done = WaitForFence(m_lastSignaledValue, timeout);
    if (done) CollectRetired();
    return done;
}
void D3D12Backend::CollectRetired() noexcept {
    const auto completed = m_fence ? m_fence->GetCompletedValue() : 0;
    for (auto it = m_buffers.begin(); it != m_buffers.end();) {
        auto& r = it->second;
        if (r.retired && r.retireFenceValue <= completed) { ReleaseBuffer(r); it = m_buffers.erase(it); }
        else ++it;
    }
    for (auto it = m_textures.begin(); it != m_textures.end();) {
        if (it->second.retired && it->second.retireFenceValue <= completed) it = m_textures.erase(it);
        else ++it;
    }
    for (auto it = m_descriptorHeaps.begin(); it != m_descriptorHeaps.end();) {
        if (it->second.retired && it->second.retireFenceValue <= completed) it = m_descriptorHeaps.erase(it);
        else ++it;
    }
}
void D3D12Backend::ReleaseBuffer(BufferRecord& b) noexcept {
    if (b.resource && b.mapped) b.resource->Unmap(0, nullptr);
    b.mapped = nullptr; b.resource.Reset();
}
void D3D12Backend::Shutdown() noexcept {
    if (m_initialized && CheckRenderThread()) (void)WaitIdle(5000);
    for (auto& e : m_buffers) ReleaseBuffer(e.second);
    m_buffers.clear(); m_textures.clear(); m_descriptorHeaps.clear();
    m_queue.Reset(); m_fence.Reset(); m_device.Reset();
    if (m_fenceEvent) { CloseHandle(m_fenceEvent); m_fenceEvent = nullptr; }
    m_initialized = false; m_renderThread = {}; m_lastSignaledValue = 0; m_nextFenceValue = 1;
}
bool D3D12Backend::CheckRenderThread() const noexcept { return m_renderThread == std::this_thread::get_id(); }
bool D3D12Backend::IsRenderThread() const noexcept { return CheckRenderThread(); }
HRESULT D3D12Backend::DeviceRemovedReason() const noexcept { return m_device ? m_device->GetDeviceRemovedReason() : m_deviceFailureReason; }
bool D3D12Backend::RecoverDevice() noexcept {
    if (m_initialized && !CheckRenderThread()) return false;
    Shutdown();
    return Initialize();
}
bool D3D12Backend::IsReady() const noexcept { return m_initialized && m_device && m_queue && m_fence && m_fenceEvent; }
void* D3D12Backend::MappedData(BackendResourceHandle h) const noexcept {
    if (!IsReady() || !CheckRenderThread() || h.generation != m_generation) return nullptr;
    const auto it = m_buffers.find(h.id);
    return it == m_buffers.end() || it->second.retired ? nullptr : it->second.mapped;
}
ID3D12Resource* D3D12Backend::GetBuffer(BackendResourceHandle h) const noexcept {
    if (!IsReady() || !CheckRenderThread() || h.generation != m_generation) return nullptr;
    const auto it = m_buffers.find(h.id);
    return it == m_buffers.end() || it->second.retired ? nullptr : it->second.resource.Get();
}
ID3D12Resource* D3D12Backend::GetTexture(BackendResourceHandle h) const noexcept {
    if (!IsReady() || !CheckRenderThread() || h.generation != m_generation) return nullptr;
    const auto it = m_textures.find(h.id);
    return it == m_textures.end() || it->second.retired ? nullptr : it->second.resource.Get();
}
ID3D12DescriptorHeap* D3D12Backend::GetNativeDescriptorHeap(BackendResourceHandle h) const noexcept {
    if (!IsReady() || !CheckRenderThread() || h.generation != m_generation) return nullptr;
    const auto it = m_descriptorHeaps.find(h.id);
    return it == m_descriptorHeaps.end() || it->second.retired ? nullptr : it->second.heap.Get();
}
}