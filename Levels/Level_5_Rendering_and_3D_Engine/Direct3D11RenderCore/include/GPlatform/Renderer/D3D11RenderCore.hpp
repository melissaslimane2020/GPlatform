#pragma once
#include <Windows.h>
#include <d3d11.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include "GPlatform/Renderer/D3D11GpuLifetime.hpp"
#include <cstdint>
#include <functional>
#include <vector>

namespace GPlatform::Renderer
{
    // Reports device/output format capabilities only; it does not imply that the corresponding render passes are implemented.
    struct D3D11RenderCapabilities
    {
        bool deviceReady = false;
        bool floatingPointRenderTarget = false;
        bool floatingPointShaderSampling = false;
        bool depthStencilTexture = false;
        bool shaderModel5 = false;
        bool hdrMonitor = false;
        bool hdrSwapChainPresentation = false;
    };

    // Shared D3D11 device, swap-chain, frame-target and low-level resource factory.
    // Scene pipelines and editor interaction remain consumers of this platform core.
    class D3D11RenderCore final
    {
    public:
        D3D11RenderCore() = default;
        ~D3D11RenderCore() = default;
        D3D11RenderCore(const D3D11RenderCore&) = delete;
        D3D11RenderCore& operator=(const D3D11RenderCore&) = delete;

        [[nodiscard]] bool Initialize(HWND window, UINT width, UINT height) noexcept;
        [[nodiscard]] bool Resize(UINT width, UINT height) noexcept;
        [[nodiscard]] bool BeginFrame(const float clearColor[4]) noexcept;
        void Present(bool vsync) noexcept;
        [[nodiscard]] bool RecoverDevice() noexcept;
        [[nodiscard]] bool ReportDeviceFailure(HRESULT reason) noexcept;
        [[nodiscard]] std::uint64_t RegisterDeviceResourceCallbacks(std::function<void()> onLost,
            std::function<bool(ID3D11Device*, std::uint64_t)> onRestored) noexcept;
        void UnregisterDeviceResourceCallbacks(std::uint64_t callbackId) noexcept;
        [[nodiscard]] D3D11GpuLifetime& GpuLifetime() noexcept { return m_gpuLifetime; }
        [[nodiscard]] bool IsDeviceLost() const noexcept { return m_deviceLost; }
        [[nodiscard]] D3D11RenderCapabilities QueryCapabilities() const noexcept;
        [[nodiscard]] HRESULT DeviceFailureReason() const noexcept { return m_deviceFailureReason; }
        [[nodiscard]] std::uint64_t DeviceGeneration() const noexcept { return m_deviceGeneration; }
        void Shutdown() noexcept;

        [[nodiscard]] bool CreateBuffer(const D3D11_BUFFER_DESC& description,
            const D3D11_SUBRESOURCE_DATA* initialData, Microsoft::WRL::ComPtr<ID3D11Buffer>* output) const noexcept;
        [[nodiscard]] bool CreateTexture2D(const D3D11_TEXTURE2D_DESC& description,
            const D3D11_SUBRESOURCE_DATA* initialData, Microsoft::WRL::ComPtr<ID3D11Texture2D>* output) const noexcept;
        [[nodiscard]] bool CreateShaderResourceView(ID3D11Resource* resource,
            const D3D11_SHADER_RESOURCE_VIEW_DESC* description,
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>* output) const noexcept;

        [[nodiscard]] bool IsReady() const noexcept
        {
            return !m_deviceLost && m_device && m_context && m_swapChain && m_renderTarget && m_depthView && m_depthState;
        }
        [[nodiscard]] ID3D11Device* Device() const noexcept { return m_deviceLost ? nullptr : m_device.Get(); }
        [[nodiscard]] ID3D11DeviceContext* Context() const noexcept { return m_deviceLost ? nullptr : m_context.Get(); }
        [[nodiscard]] ID3D11RenderTargetView* RenderTarget() const noexcept { return m_deviceLost ? nullptr : m_renderTarget.Get(); }
        [[nodiscard]] ID3D11DepthStencilView* DepthTarget() const noexcept { return m_deviceLost ? nullptr : m_depthView.Get(); }
        [[nodiscard]] ID3D11DepthStencilState* DepthState() const noexcept { return m_deviceLost ? nullptr : m_depthState.Get(); }

    private:
        void NotifyDeviceLost() noexcept;
        [[nodiscard]] bool CreateDeviceAndSwapChain(HWND window, UINT width, UINT height) noexcept;
        [[nodiscard]] bool CreateBackBufferTarget() noexcept;
        [[nodiscard]] bool CreateDepthTarget() noexcept;

        Microsoft::WRL::ComPtr<ID3D11Device> m_device;
        Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;
        Microsoft::WRL::ComPtr<IDXGISwapChain> m_swapChain;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> m_renderTarget;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> m_depthTexture;
        Microsoft::WRL::ComPtr<ID3D11DepthStencilView> m_depthView;
        Microsoft::WRL::ComPtr<ID3D11DepthStencilState> m_depthState;
        UINT m_width = 1;
        UINT m_height = 1;
        HWND m_window = nullptr;
        bool m_deviceLost = false;
        bool m_resourcesNotifiedLost = false;
        HRESULT m_deviceFailureReason = S_OK;
        std::uint64_t m_deviceGeneration = 0;
        D3D11GpuLifetime m_gpuLifetime;
        struct DeviceResourceCallbacks
        {
            std::uint64_t id = 0;
            std::function<void()> onLost;
            std::function<bool(ID3D11Device*, std::uint64_t)> onRestored;
        };
        std::vector<DeviceResourceCallbacks> m_resourceCallbacks;
        std::uint64_t m_nextResourceCallbackId = 1;
    };
}
