#pragma once

#include "GPlatform/Media/MediaFoundationDecoder.hpp"
#include "GPlatform/Renderer/D3D11RenderCore.hpp"

#include <d3d11.h>
#include <wrl/client.h>
#include <cstdint>
#include <vector>

namespace GPlatform::Renderer
{
    // Full-screen D3D11 video preview compositor. Upload is called on the render
    // thread with a decoded RGB32 frame; Render draws it into the active core target.
    class D3D11VideoFramePresenter final
    {
    public:
        explicit D3D11VideoFramePresenter(D3D11RenderCore& core) noexcept : m_core(core) {}
        ~D3D11VideoFramePresenter();
        D3D11VideoFramePresenter(const D3D11VideoFramePresenter&) = delete;
        D3D11VideoFramePresenter& operator=(const D3D11VideoFramePresenter&) = delete;

        [[nodiscard]] bool Initialize() noexcept;
        [[nodiscard]] bool Upload(const Media::DecodedSample& frame) noexcept;
        [[nodiscard]] bool Render() noexcept;
        void Shutdown() noexcept;
        [[nodiscard]] bool HasFrame() const noexcept { return m_shaderView != nullptr; }
        [[nodiscard]] bool IsInitialized() const noexcept { return m_initialized; }
        [[nodiscard]] std::uint32_t Width() const noexcept { return m_width; }
        [[nodiscard]] std::uint32_t Height() const noexcept { return m_height; }

    private:
        struct Vertex { float position[3]; float uv[2]; };
        [[nodiscard]] bool CreateFrameTexture(std::uint32_t width, std::uint32_t height) noexcept;
        void ReleaseGpuObjects(bool deferUntilFence) noexcept;

        D3D11RenderCore& m_core;
        Microsoft::WRL::ComPtr<ID3D11VertexShader> m_vertexShader;
        Microsoft::WRL::ComPtr<ID3D11PixelShader> m_pixelShader;
        Microsoft::WRL::ComPtr<ID3D11InputLayout> m_inputLayout;
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_vertexBuffer;
        Microsoft::WRL::ComPtr<ID3D11SamplerState> m_sampler;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> m_frameTexture;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_shaderView;
        std::vector<std::byte> m_rowScratch;
        std::uint32_t m_width = 0;
        std::uint32_t m_height = 0;
        bool m_initialized = false;
        std::uint64_t m_deviceCallbackToken = 0;
    };
}
