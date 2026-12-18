#include "GPlatform/Renderer/D3D11RenderCore.hpp"

#include <iterator>
#include <algorithm>
#include <utility>

namespace GPlatform::Renderer
{
    bool D3D11RenderCore::Initialize(const HWND window, const UINT width, const UINT height) noexcept
    {
        if (!window || m_device || width == 0 || height == 0) return false;
        m_window = window;
        m_width = width;
        m_height = height;
        if (!CreateDeviceAndSwapChain(window, width, height) ||
            !CreateBackBufferTarget() || !CreateDepthTarget() ||
            !m_gpuLifetime.Initialize(m_device.Get(), m_context.Get()))
        {
            Shutdown();
            return false;
        }
        m_deviceLost = false;
        m_resourcesNotifiedLost = false;
        m_deviceFailureReason = S_OK;
        ++m_deviceGeneration;

        // Registered owners may outlive an orderly Shutdown/Initialize cycle.
        // Recreate their device-bound resources for every successfully initialized
        // device, not only after the explicit device-loss recovery path.
        for (auto& callback : m_resourceCallbacks)
        {
            try
            {
                if (callback.onRestored && !callback.onRestored(m_device.Get(), m_deviceGeneration))
                {
                    m_deviceFailureReason = E_FAIL;
                    Shutdown();
                    return false;
                }
            }
            catch (...)
            {
                m_deviceFailureReason = E_FAIL;
                Shutdown();
                return false;
            }
        }
        return true;
    }

    void D3D11RenderCore::NotifyDeviceLost() noexcept
    {
        if (m_resourcesNotifiedLost) return;
        m_resourcesNotifiedLost = true;
        for (auto& callback : m_resourceCallbacks)
        {
            try { if (callback.onLost) callback.onLost(); }
            catch (...) { /* Continue notifying other resource owners. */ }
        }
    }

    bool D3D11RenderCore::CreateDeviceAndSwapChain(const HWND window, const UINT width, const UINT height) noexcept
    {
        DXGI_SWAP_CHAIN_DESC description{};
        description.BufferCount = 2;
        description.BufferDesc.Width = width;
        description.BufferDesc.Height = height;
        description.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        description.BufferDesc.RefreshRate = {60, 1};
        description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        description.OutputWindow = window;
        description.SampleDesc.Count = 1;
        description.Windowed = TRUE;
        description.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

        constexpr D3D_FEATURE_LEVEL featureLevels[]{
            D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0
        };
        D3D_FEATURE_LEVEL selectedLevel{};
        HRESULT result = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT, featureLevels, static_cast<UINT>(std::size(featureLevels)),
            D3D11_SDK_VERSION, &description, &m_swapChain, &m_device, &selectedLevel, &m_context);
        if (FAILED(result))
        {
            m_swapChain.Reset();
            m_context.Reset();
            m_device.Reset();
            result = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr,
                D3D11_CREATE_DEVICE_BGRA_SUPPORT, featureLevels, static_cast<UINT>(std::size(featureLevels)),
                D3D11_SDK_VERSION, &description, &m_swapChain, &m_device, &selectedLevel, &m_context);
        }
        return SUCCEEDED(result);
    }

    bool D3D11RenderCore::CreateBackBufferTarget() noexcept
    {
        Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
        return m_swapChain &&
            SUCCEEDED(m_swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer))) &&
            SUCCEEDED(m_device->CreateRenderTargetView(backBuffer.Get(), nullptr, &m_renderTarget));
    }

    bool D3D11RenderCore::CreateDepthTarget() noexcept
    {
        m_depthView.Reset();
        m_depthState.Reset();
        m_depthTexture.Reset();

        D3D11_TEXTURE2D_DESC textureDescription{};
        textureDescription.Width = m_width;
        textureDescription.Height = m_height;
        textureDescription.MipLevels = 1;
        textureDescription.ArraySize = 1;
        textureDescription.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        textureDescription.SampleDesc.Count = 1;
        textureDescription.Usage = D3D11_USAGE_DEFAULT;
        textureDescription.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        if (FAILED(m_device->CreateTexture2D(&textureDescription, nullptr, m_depthTexture.ReleaseAndGetAddressOf())) ||
            FAILED(m_device->CreateDepthStencilView(m_depthTexture.Get(), nullptr, m_depthView.ReleaseAndGetAddressOf())))
            return false;

        D3D11_DEPTH_STENCIL_DESC stateDescription{};
        stateDescription.DepthEnable = TRUE;
        stateDescription.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        stateDescription.DepthFunc = D3D11_COMPARISON_LESS;
        stateDescription.StencilEnable = FALSE;
        return SUCCEEDED(m_device->CreateDepthStencilState(&stateDescription, m_depthState.ReleaseAndGetAddressOf()));
    }

    bool D3D11RenderCore::Resize(const UINT width, const UINT height) noexcept
    {
        if (!m_swapChain || !m_context || m_deviceLost || width == 0 || height == 0) return false;
        if (width == m_width && height == m_height) return true;
        if (!m_gpuLifetime.WaitIdle(5000)) return false;

        const UINT previousWidth = m_width;
        const UINT previousHeight = m_height;
        m_context->OMSetRenderTargets(0, nullptr, nullptr);
        m_renderTarget.Reset();
        m_depthView.Reset();
        m_depthState.Reset();
        m_depthTexture.Reset();

        const auto markUnrecoverable = [this](const HRESULT reason) noexcept
        {
            m_deviceFailureReason = FAILED(reason) ? reason : E_FAIL;
            m_deviceLost = true;
            NotifyDeviceLost();
            m_gpuLifetime.AbandonDevice();
        };

        const auto restorePreviousTargets = [this, previousWidth, previousHeight]() noexcept
        {
            m_width = previousWidth;
            m_height = previousHeight;
            return CreateBackBufferTarget() && CreateDepthTarget();
        };

        const HRESULT resizeResult = m_swapChain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0);
        if (FAILED(resizeResult))
        {
            if (resizeResult == DXGI_ERROR_DEVICE_REMOVED || resizeResult == DXGI_ERROR_DEVICE_RESET ||
                resizeResult == DXGI_ERROR_DEVICE_HUNG)
            {
                (void)ReportDeviceFailure(resizeResult);
                return false;
            }

            if (!restorePreviousTargets())
            {
                m_renderTarget.Reset();
                m_depthView.Reset();
                m_depthState.Reset();
                m_depthTexture.Reset();
                markUnrecoverable(resizeResult);
            }
            return false;
        }

        m_width = width;
        m_height = height;
        if (CreateBackBufferTarget() && CreateDepthTarget()) return true;

        // ResizeBuffers succeeded but a dependent target could not be recreated.
        // Roll the swap chain back to its previous dimensions before exposing the
        // core again; never leave a half-created target set marked as usable.
        m_renderTarget.Reset();
        m_depthView.Reset();
        m_depthState.Reset();
        m_depthTexture.Reset();
        const HRESULT rollbackResult = m_swapChain->ResizeBuffers(
            0, previousWidth, previousHeight, DXGI_FORMAT_UNKNOWN, 0);
        if (SUCCEEDED(rollbackResult) && restorePreviousTargets()) return false;

        if (rollbackResult == DXGI_ERROR_DEVICE_REMOVED || rollbackResult == DXGI_ERROR_DEVICE_RESET ||
            rollbackResult == DXGI_ERROR_DEVICE_HUNG)
        {
            (void)ReportDeviceFailure(rollbackResult);
        }
        else
        {
            m_renderTarget.Reset();
            m_depthView.Reset();
            m_depthState.Reset();
            m_depthTexture.Reset();
            markUnrecoverable(rollbackResult);
        }
        return false;
    }

    bool D3D11RenderCore::BeginFrame(const float clearColor[4]) noexcept
    {
        if (!IsReady() || !clearColor || m_width == 0 || m_height == 0) return false;
        ID3D11RenderTargetView* target = m_renderTarget.Get();
        m_context->OMSetRenderTargets(1, &target, m_depthView.Get());
        m_context->OMSetDepthStencilState(m_depthState.Get(), 0);
        m_context->ClearRenderTargetView(m_renderTarget.Get(), clearColor);
        m_context->ClearDepthStencilView(m_depthView.Get(),
            D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);

        D3D11_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(m_width);
        viewport.Height = static_cast<float>(m_height);
        viewport.MinDepth = 0.0f;
        viewport.MaxDepth = 1.0f;
        m_context->RSSetViewports(1, &viewport);
        return true;
    }

    bool D3D11RenderCore::CreateBuffer(const D3D11_BUFFER_DESC& description,
        const D3D11_SUBRESOURCE_DATA* initialData,
        Microsoft::WRL::ComPtr<ID3D11Buffer>* output) const noexcept
    {
        if (!output || !m_device || m_deviceLost) return false;
        output->Reset();
        return SUCCEEDED(m_device->CreateBuffer(&description, initialData, output->ReleaseAndGetAddressOf()));
    }

    bool D3D11RenderCore::CreateTexture2D(const D3D11_TEXTURE2D_DESC& description,
        const D3D11_SUBRESOURCE_DATA* initialData,
        Microsoft::WRL::ComPtr<ID3D11Texture2D>* output) const noexcept
    {
        if (!output || !m_device || m_deviceLost) return false;
        output->Reset();
        return SUCCEEDED(m_device->CreateTexture2D(&description, initialData, output->ReleaseAndGetAddressOf()));
    }

    bool D3D11RenderCore::CreateShaderResourceView(ID3D11Resource* resource,
        const D3D11_SHADER_RESOURCE_VIEW_DESC* description,
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>* output) const noexcept
    {
        if (!output || !m_device || m_deviceLost || !resource) return false;
        output->Reset();
        return SUCCEEDED(m_device->CreateShaderResourceView(resource, description, output->ReleaseAndGetAddressOf()));
    }

    void D3D11RenderCore::Present(const bool vsync) noexcept
    {
        if (!IsReady() || m_deviceLost) return;
        if (!m_gpuLifetime.Process())
        {
            const HRESULT reason = m_device ? m_device->GetDeviceRemovedReason() : S_OK;
            if (reason == DXGI_ERROR_DEVICE_REMOVED || reason == DXGI_ERROR_DEVICE_RESET ||
                reason == DXGI_ERROR_DEVICE_HUNG)
                (void)ReportDeviceFailure(reason);
            return;
        }
        const HRESULT result = m_swapChain->Present(vsync ? 1U : 0U, 0);
        if (result == DXGI_ERROR_DEVICE_REMOVED || result == DXGI_ERROR_DEVICE_RESET ||
            result == DXGI_ERROR_DEVICE_HUNG)
        {
            (void)ReportDeviceFailure(result);
        }
    }

    bool D3D11RenderCore::ReportDeviceFailure(const HRESULT reason) noexcept
    {
        if (reason != DXGI_ERROR_DEVICE_REMOVED && reason != DXGI_ERROR_DEVICE_RESET &&
            reason != DXGI_ERROR_DEVICE_HUNG)
            return false;
        if (m_deviceLost) return true;
        const HRESULT removedReason = m_device ? m_device->GetDeviceRemovedReason() : S_OK;
        m_deviceFailureReason = FAILED(removedReason) ? removedReason : reason;
        m_deviceLost = true;
        NotifyDeviceLost();
        m_gpuLifetime.AbandonDevice();
        return true;
    }

    std::uint64_t D3D11RenderCore::RegisterDeviceResourceCallbacks(
        std::function<void()> onLost,
        std::function<bool(ID3D11Device*, std::uint64_t)> onRestored) noexcept
    {
        if (!onLost && !onRestored) return 0;
        try
        {
            const std::uint64_t id = m_nextResourceCallbackId++;
            m_resourceCallbacks.push_back({id, std::move(onLost), std::move(onRestored)});
            if (m_deviceLost)
            {
                auto& callback = m_resourceCallbacks.back();
                try { if (callback.onLost) callback.onLost(); }
                catch (...) {}
            }
            return id;
        }
        catch (...) { return 0; }
    }

    void D3D11RenderCore::UnregisterDeviceResourceCallbacks(const std::uint64_t callbackId) noexcept
    {
        if (callbackId == 0) return;
        const auto found = std::remove_if(m_resourceCallbacks.begin(), m_resourceCallbacks.end(),
            [callbackId](const DeviceResourceCallbacks& callback) { return callback.id == callbackId; });
        m_resourceCallbacks.erase(found, m_resourceCallbacks.end());
    }

    bool D3D11RenderCore::RecoverDevice() noexcept
    {
        if (!m_deviceLost || !m_window) return false;
        m_gpuLifetime.AbandonDevice();
        if (m_context) m_context->ClearState();
        m_depthState.Reset();
        m_depthView.Reset();
        m_depthTexture.Reset();
        m_renderTarget.Reset();
        m_swapChain.Reset();
        m_context.Reset();
        m_device.Reset();

        if (!CreateDeviceAndSwapChain(m_window, m_width, m_height) ||
            !CreateBackBufferTarget() || !CreateDepthTarget() ||
            !m_gpuLifetime.Initialize(m_device.Get(), m_context.Get()))
        {
            const HRESULT failure = m_device ? m_device->GetDeviceRemovedReason() : E_FAIL;
            m_gpuLifetime.AbandonDevice();
            m_depthState.Reset();
            m_depthView.Reset();
            m_depthTexture.Reset();
            m_renderTarget.Reset();
            m_swapChain.Reset();
            m_context.Reset();
            m_device.Reset();
            m_deviceLost = true;
            m_deviceFailureReason = FAILED(failure) ? failure : E_FAIL;
            return false;
        }

        ++m_deviceGeneration;
        m_deviceLost = false;
        m_resourcesNotifiedLost = false;
        for (auto& callback : m_resourceCallbacks)
        {
            try
            {
                if (callback.onRestored && !callback.onRestored(m_device.Get(), m_deviceGeneration))
                {
                    m_deviceLost = true;
                    m_deviceFailureReason = E_FAIL;
                    NotifyDeviceLost();
                    m_gpuLifetime.AbandonDevice();
                    return false;
                }
            }
            catch (...)
            {
                m_deviceLost = true;
                m_deviceFailureReason = E_FAIL;
                NotifyDeviceLost();
                m_gpuLifetime.AbandonDevice();
                return false;
            }
        }
        m_deviceLost = false;
        m_resourcesNotifiedLost = false;
        m_deviceFailureReason = S_OK;
        return true;
    }

    void D3D11RenderCore::Shutdown() noexcept
    {
        // Drain the GPU before resource owners release their device-bound objects.
        m_gpuLifetime.Shutdown();
        if (m_device) NotifyDeviceLost();
        if (m_context) m_context->ClearState();
        m_depthState.Reset();
        m_depthView.Reset();
        m_depthTexture.Reset();
        m_renderTarget.Reset();
        m_swapChain.Reset();
        m_context.Reset();
        m_device.Reset();
        m_window = nullptr;
        m_deviceLost = false;
        m_deviceFailureReason = S_OK;
        m_width = m_height = 1;
    }

    D3D11RenderCapabilities D3D11RenderCore::QueryCapabilities() const noexcept
    {
        D3D11RenderCapabilities capabilities{};
        capabilities.deviceReady = IsReady();
        if (!m_device || m_deviceLost) return capabilities;

        capabilities.shaderModel5 = m_device->GetFeatureLevel() >= D3D_FEATURE_LEVEL_11_0;
        UINT formatSupport = 0;
        if (SUCCEEDED(m_device->CheckFormatSupport(DXGI_FORMAT_R16G16B16A16_FLOAT, &formatSupport)))
        {
            capabilities.floatingPointRenderTarget =
                (formatSupport & D3D11_FORMAT_SUPPORT_RENDER_TARGET) != 0;
            capabilities.floatingPointShaderSampling =
                (formatSupport & D3D11_FORMAT_SUPPORT_SHADER_SAMPLE) != 0;
        }
        formatSupport = 0;
        if (SUCCEEDED(m_device->CheckFormatSupport(DXGI_FORMAT_D32_FLOAT, &formatSupport)))
            capabilities.depthStencilTexture =
                (formatSupport & D3D11_FORMAT_SUPPORT_DEPTH_STENCIL) != 0;

        Microsoft::WRL::ComPtr<IDXGIOutput> output;
        Microsoft::WRL::ComPtr<IDXGIOutput6> output6;
        DXGI_OUTPUT_DESC1 outputDescription{};
        if (m_swapChain && SUCCEEDED(m_swapChain->GetContainingOutput(&output)) &&
            SUCCEEDED(output.As(&output6)) && SUCCEEDED(output6->GetDesc1(&outputDescription)))
        {
            capabilities.hdrMonitor = outputDescription.BitsPerColor >= 10 &&
                outputDescription.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
        }

        Microsoft::WRL::ComPtr<IDXGISwapChain3> swapChain3;
        if (m_swapChain && SUCCEEDED(m_swapChain.As(&swapChain3)))
        {
            UINT colorSpaceSupport = 0;
            if (SUCCEEDED(swapChain3->CheckColorSpaceSupport(
                DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020, &colorSpaceSupport)))
            {
                capabilities.hdrSwapChainPresentation =
                    (colorSpaceSupport & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT) != 0;
            }
        }
        return capabilities;
    }


}
