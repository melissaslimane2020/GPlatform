#pragma once
#include <Windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

namespace GPlatform::Renderer
{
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
            return m_device && m_context && m_swapChain && m_renderTarget && m_depthView && m_depthState;
        }
        [[nodiscard]] ID3D11Device* Device() const noexcept { return m_device.Get(); }
        [[nodiscard]] ID3D11DeviceContext* Context() const noexcept { return m_context.Get(); }
        [[nodiscard]] ID3D11RenderTargetView* RenderTarget() const noexcept { return m_renderTarget.Get(); }
        [[nodiscard]] ID3D11DepthStencilView* DepthTarget() const noexcept { return m_depthView.Get(); }
        [[nodiscard]] ID3D11DepthStencilState* DepthState() const noexcept { return m_depthState.Get(); }

    private:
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
    };
}
