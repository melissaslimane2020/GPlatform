#pragma once
#include "GPlatform/Renderer/D3D12Backend.hpp"
#include <dxgi1_6.h>
#include <vector>
namespace GPlatform::Renderer {
struct D3D12SwapchainDesc {
    HWND window=nullptr;
    std::uint32_t width=0,height=0,bufferCount=3;
    DXGI_FORMAT colorFormat=DXGI_FORMAT_R8G8B8A8_UNORM;
    DXGI_FORMAT depthFormat=DXGI_FORMAT_D32_FLOAT;
    bool allowTearing=true;
};
// Presentation resources are owned here; device and direct queue remain backend-owned.
// All methods are render-thread-affine. Borrowed resources expire on resize or recovery.
class D3D12Swapchain final {
public:
    explicit D3D12Swapchain(D3D12Backend& backend) noexcept : m_backend(backend) {}
    ~D3D12Swapchain(){ Shutdown(); }
    D3D12Swapchain(const D3D12Swapchain&)=delete;
    D3D12Swapchain& operator=(const D3D12Swapchain&)=delete;
    [[nodiscard]] bool Initialize(const D3D12SwapchainDesc&) noexcept;
    [[nodiscard]] bool Resize(std::uint32_t,std::uint32_t) noexcept;
    [[nodiscard]] bool PrepareFrame() noexcept;
    [[nodiscard]] bool RecordClear(ID3D12GraphicsCommandList*,const float[4],float depth=1.0f) noexcept;
    [[nodiscard]] bool Present(bool vsync=true) noexcept;
    [[nodiscard]] bool WaitForAllFrames(std::uint32_t timeoutMilliseconds=5000) noexcept;
    [[nodiscard]] bool RecreateAfterDeviceRecovery() noexcept;
    void Shutdown() noexcept;
    [[nodiscard]] bool IsReady() const noexcept;
    [[nodiscard]] bool IsSuspended() const noexcept { return m_suspended; }
    [[nodiscard]] bool IsDeviceLost() const noexcept { return m_deviceLost; }
    [[nodiscard]] HRESULT DeviceFailureReason() const noexcept { return m_deviceFailureReason; }
    [[nodiscard]] std::uint32_t CurrentBackBufferIndex() const noexcept { return m_currentIndex; }
    [[nodiscard]] std::uint32_t Width() const noexcept { return m_width; }
    [[nodiscard]] std::uint32_t Height() const noexcept { return m_height; }
    [[nodiscard]] ID3D12Resource* CurrentBackBuffer() const noexcept;
    [[nodiscard]] ID3D12Resource* CurrentDepthBuffer() const noexcept;
    [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE CurrentRenderTargetView() const noexcept;
    [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE CurrentDepthStencilView() const noexcept;
private:
    struct Frame { Microsoft::WRL::ComPtr<ID3D12Resource> back,depth; std::uint64_t fence=0; };
    [[nodiscard]] bool CreateChainAndTargets() noexcept;
    [[nodiscard]] bool CreateTargets() noexcept;
    [[nodiscard]] bool WaitFrame(std::uint32_t,std::uint32_t) noexcept;
    [[nodiscard]] bool SignalFrame(std::uint32_t) noexcept;
    [[nodiscard]] bool Fail(HRESULT) noexcept;
    void ReleaseTargets() noexcept;
    [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE Rtv(std::uint32_t) const noexcept;
    [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE Dsv(std::uint32_t) const noexcept;
    D3D12Backend& m_backend;
    D3D12SwapchainDesc m_desc{};
    Microsoft::WRL::ComPtr<IDXGISwapChain3> m_chain;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_rtv,m_dsv;
    Microsoft::WRL::ComPtr<ID3D12Fence> m_fence;
    HANDLE m_event=nullptr;
    std::vector<Frame> m_frames;
    UINT m_rtvStep=0,m_dsvStep=0;
    std::uint64_t m_nextFence=1;
    std::uint32_t m_index=0,m_width=0,m_height=0;
    bool m_tearing=false,m_suspended=false,m_deviceLost=false,m_prepared=false;
    HRESULT m_failure=S_OK;
};
}
