#pragma once
#include "GPlatform/Renderer/IRenderBackend.hpp"
#include <Windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <thread>
#include <unordered_map>

namespace GPlatform::Renderer {
struct D3D12TextureDesc {
    std::uint32_t width = 0, height = 0;
    std::uint16_t arraySize = 1, mipLevels = 1;
    DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM;
    D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE;
    D3D12_RESOURCE_STATES initialState = D3D12_RESOURCE_STATE_COMMON;
};
struct D3D12DescriptorHeapDesc {
    D3D12_DESCRIPTOR_HEAP_TYPE type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    std::uint32_t descriptorCount = 0;
    bool shaderVisible = false;
};
struct D3D12Descriptor {
    D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
    D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
    std::uint32_t index = 0;
    explicit operator bool() const noexcept { return cpu.ptr != 0; }
};

class D3D12Backend final : public IRenderBackend {
public:
    explicit D3D12Backend(bool forceWarp = false) noexcept : m_forceWarp(forceWarp) {}
    ~D3D12Backend() override { Shutdown(); }
    [[nodiscard]] bool Initialize() noexcept override;
    [[nodiscard]] bool RecoverDevice() noexcept;
    [[nodiscard]] bool IsRenderThread() const noexcept;
    [[nodiscard]] HRESULT DeviceRemovedReason() const noexcept;
    [[nodiscard]] bool CreateBuffer(const BackendBufferDesc&, const void*, BackendResourceHandle*) noexcept override;
    [[nodiscard]] bool CreateTexture(const D3D12TextureDesc&, BackendResourceHandle*) noexcept;
    [[nodiscard]] bool CreateDescriptorHeap(const D3D12DescriptorHeapDesc&, BackendResourceHandle*) noexcept;
    [[nodiscard]] bool GetDescriptor(BackendResourceHandle, std::uint32_t, D3D12Descriptor*) const noexcept;
    [[nodiscard]] bool CreateShaderResourceView(BackendResourceHandle texture, BackendResourceHandle heap, std::uint32_t index, const D3D12_SHADER_RESOURCE_VIEW_DESC* = nullptr) noexcept;
    [[nodiscard]] bool CreateUnorderedAccessView(BackendResourceHandle texture, BackendResourceHandle heap, std::uint32_t index, const D3D12_UNORDERED_ACCESS_VIEW_DESC* = nullptr) noexcept;
    [[nodiscard]] bool CreateRenderTargetView(BackendResourceHandle texture, BackendResourceHandle heap, std::uint32_t index, const D3D12_RENDER_TARGET_VIEW_DESC* = nullptr) noexcept;
    [[nodiscard]] bool CreateDepthStencilView(BackendResourceHandle texture, BackendResourceHandle heap, std::uint32_t index, const D3D12_DEPTH_STENCIL_VIEW_DESC* = nullptr) noexcept;
    [[nodiscard]] bool CreateSampler(BackendResourceHandle heap, std::uint32_t index, const D3D12_SAMPLER_DESC&) noexcept;
    [[nodiscard]] bool TransitionResource(ID3D12GraphicsCommandList*, BackendResourceHandle, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after, UINT subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES) const noexcept;
    [[nodiscard]] bool CreateGraphicsPipeline(const D3D12_GRAPHICS_PIPELINE_STATE_DESC&, Microsoft::WRL::ComPtr<ID3D12PipelineState>*) noexcept;
    [[nodiscard]] bool CreateComputePipeline(const D3D12_COMPUTE_PIPELINE_STATE_DESC&, Microsoft::WRL::ComPtr<ID3D12PipelineState>*) noexcept;
    [[nodiscard]] void* NativeResource(BackendResourceHandle) const noexcept override;
    [[nodiscard]] bool RetireResource(BackendResourceHandle) noexcept override;
    [[nodiscard]] bool Submit() noexcept override;
    [[nodiscard]] bool WaitIdle(std::uint32_t) noexcept override;
    void Shutdown() noexcept override;
    [[nodiscard]] bool IsReady() const noexcept override;
    [[nodiscard]] RenderBackendApi Api() const noexcept override { return RenderBackendApi::Direct3D12; }
    [[nodiscard]] std::uint64_t DeviceGeneration() const noexcept override { return m_generation; }
    [[nodiscard]] bool Execute(ID3D12CommandList* const*, UINT) noexcept;
    [[nodiscard]] ID3D12Device* Device() const noexcept { return m_device.Get(); }
    [[nodiscard]] ID3D12CommandQueue* Queue() const noexcept { return m_queue.Get(); }
    [[nodiscard]] ID3D12Resource* GetBuffer(BackendResourceHandle) const noexcept;
    [[nodiscard]] ID3D12Resource* GetTexture(BackendResourceHandle) const noexcept;
    [[nodiscard]] ID3D12DescriptorHeap* GetNativeDescriptorHeap(BackendResourceHandle) const noexcept;
    [[nodiscard]] void* MappedData(BackendResourceHandle) const noexcept;
    [[nodiscard]] std::uint64_t LastSubmittedFenceValue() const noexcept { return m_lastSignaledValue; }
private:
    struct BufferRecord { Microsoft::WRL::ComPtr<ID3D12Resource> resource; void* mapped=nullptr; std::uint64_t retireFenceValue=0; bool retired=false; };
    struct TextureRecord { Microsoft::WRL::ComPtr<ID3D12Resource> resource; std::uint64_t retireFenceValue=0; bool retired=false; };
    struct HeapRecord { Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap; D3D12_DESCRIPTOR_HEAP_TYPE type{}; UINT count=0, increment=0; std::uint64_t retireFenceValue=0; bool shaderVisible=false, retired=false; };
    [[nodiscard]] bool CheckRenderThread() const noexcept;
    [[nodiscard]] bool SignalFence() noexcept;
    [[nodiscard]] bool WaitForFence(std::uint64_t,std::uint32_t) noexcept;
    void CollectRetired() noexcept;
    static void ReleaseBuffer(BufferRecord&) noexcept;
    bool m_forceWarp=false,m_initialized=false;
    HRESULT m_deviceFailureReason=S_OK;
    std::thread::id m_renderThread{};
    Microsoft::WRL::ComPtr<ID3D12Device> m_device;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> m_queue;
    Microsoft::WRL::ComPtr<ID3D12Fence> m_fence;
    HANDLE m_fenceEvent=nullptr;
    std::uint64_t m_nextFenceValue=1,m_lastSignaledValue=0,m_generation=0,m_nextResourceId=1;
    std::unordered_map<std::uint64_t,BufferRecord> m_buffers;
    std::unordered_map<std::uint64_t,TextureRecord> m_textures;
    std::unordered_map<std::uint64_t,HeapRecord> m_descriptorHeaps;
};
}