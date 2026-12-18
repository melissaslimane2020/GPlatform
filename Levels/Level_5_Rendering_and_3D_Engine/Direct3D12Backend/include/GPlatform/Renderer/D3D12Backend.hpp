#pragma once
#include "GPlatform/Renderer/IRenderBackend.hpp"
#include <Windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <thread>
#include <unordered_map>
namespace GPlatform::Renderer {
class D3D12Backend final : public IRenderBackend {
public:
 explicit D3D12Backend(bool forceWarp=false) noexcept : m_forceWarp(forceWarp) {}
 ~D3D12Backend() override { Shutdown(); }
 [[nodiscard]] bool Initialize() noexcept override;
 [[nodiscard]] bool CreateBuffer(const BackendBufferDesc&,const void*,BackendResourceHandle*) noexcept override;
 [[nodiscard]] void* NativeResource(BackendResourceHandle) const noexcept override;
 [[nodiscard]] bool RetireResource(BackendResourceHandle) noexcept override;
 [[nodiscard]] bool Submit() noexcept override;
 [[nodiscard]] bool WaitIdle(std::uint32_t) noexcept override;
 void Shutdown() noexcept override;
 [[nodiscard]] bool IsReady() const noexcept override;
 [[nodiscard]] RenderBackendApi Api() const noexcept override { return RenderBackendApi::Direct3D12; }
 [[nodiscard]] std::uint64_t DeviceGeneration() const noexcept override { return m_generation; }
 [[nodiscard]] bool Execute(ID3D12CommandList* const*,UINT) noexcept;
 [[nodiscard]] ID3D12Device* Device() const noexcept { return m_device.Get(); }
 [[nodiscard]] ID3D12CommandQueue* Queue() const noexcept { return m_queue.Get(); }
 [[nodiscard]] ID3D12Resource* GetBuffer(BackendResourceHandle) const noexcept;
 [[nodiscard]] void* MappedData(BackendResourceHandle) const noexcept;
 [[nodiscard]] std::uint64_t LastSubmittedFenceValue() const noexcept { return m_lastSignaledValue; }
private:
 struct BufferRecord { Microsoft::WRL::ComPtr<ID3D12Resource> resource; void* mapped=nullptr; std::uint64_t retireFenceValue=0; bool retired=false; };
 [[nodiscard]] bool CheckRenderThread() const noexcept;
 [[nodiscard]] bool SignalFence() noexcept;
 [[nodiscard]] bool WaitForFence(std::uint64_t,std::uint32_t) noexcept;
 void CollectRetired() noexcept;
 static void ReleaseBuffer(BufferRecord&) noexcept;
 bool m_forceWarp=false,m_initialized=false;
 std::thread::id m_renderThread{};
 Microsoft::WRL::ComPtr<ID3D12Device> m_device;
 Microsoft::WRL::ComPtr<ID3D12CommandQueue> m_queue;
 Microsoft::WRL::ComPtr<ID3D12Fence> m_fence;
 HANDLE m_fenceEvent=nullptr;
 std::uint64_t m_nextFenceValue=1,m_lastSignaledValue=0,m_generation=0,m_nextResourceId=1;
 std::unordered_map<std::uint64_t,BufferRecord> m_buffers;
};
}
