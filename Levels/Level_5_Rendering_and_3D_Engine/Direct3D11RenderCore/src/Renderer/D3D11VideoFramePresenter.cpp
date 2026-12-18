#include "GPlatform/Renderer/D3D11VideoFramePresenter.hpp"

#include <d3dcompiler.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <utility>
#include <limits>
#include <utility>

namespace GPlatform::Renderer
{
    namespace
    {
        template<typename T>
        void RetireObject(D3D11GpuLifetime& queue, Microsoft::WRL::ComPtr<T>& object,
            const bool deferUntilFence) noexcept
        {
            if (!object) return;
            if (deferUntilFence)
            {
                Microsoft::WRL::ComPtr<IUnknown> unknown;
                if (SUCCEEDED(object.As(&unknown))) (void)queue.Retire(std::move(unknown));
            }
            object.Reset();
        }
    }

    D3D11VideoFramePresenter::~D3D11VideoFramePresenter()
    {
        Shutdown();
        if (m_deviceCallbackToken != 0)
            m_core.UnregisterDeviceResourceCallbacks(m_deviceCallbackToken);
    }

    bool D3D11VideoFramePresenter::Initialize() noexcept
    {
        if (m_initialized) return true;
        if (!m_core.IsReady()) return false;
        static constexpr char shaderSource[] = R"(
            struct VSInput { float3 position : POSITION; float2 uv : TEXCOORD0; };
            struct VSOutput { float4 position : SV_POSITION; float2 uv : TEXCOORD0; };
            VSOutput VSMain(VSInput input) {
                VSOutput output;
                output.position = float4(input.position, 1.0);
                output.uv = input.uv;
                return output;
            }
            Texture2D videoTexture : register(t0);
            SamplerState videoSampler : register(s0);
            float4 PSMain(VSOutput input) : SV_TARGET {
                return videoTexture.Sample(videoSampler, input.uv);
            }
        )";

        Microsoft::WRL::ComPtr<ID3DBlob> vertexCode, pixelCode, errors;
        HRESULT hr = D3DCompile(shaderSource, sizeof(shaderSource) - 1, nullptr, nullptr, nullptr,
            "VSMain", "vs_4_0", D3DCOMPILE_ENABLE_STRICTNESS, 0, &vertexCode, &errors);
        if (FAILED(hr)) return false;
        errors.Reset();
        hr = D3DCompile(shaderSource, sizeof(shaderSource) - 1, nullptr, nullptr, nullptr,
            "PSMain", "ps_4_0", D3DCOMPILE_ENABLE_STRICTNESS, 0, &pixelCode, &errors);
        if (FAILED(hr)) return false;

        auto* device = m_core.Device();
        if (FAILED(device->CreateVertexShader(vertexCode->GetBufferPointer(), vertexCode->GetBufferSize(),
            nullptr, &m_vertexShader)) ||
            FAILED(device->CreatePixelShader(pixelCode->GetBufferPointer(), pixelCode->GetBufferSize(),
                nullptr, &m_pixelShader)))
            return false;

        constexpr D3D11_INPUT_ELEMENT_DESC layout[]{
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0}
        };
        if (FAILED(device->CreateInputLayout(layout, static_cast<UINT>(std::size(layout)),
            vertexCode->GetBufferPointer(), vertexCode->GetBufferSize(), &m_inputLayout)))
            return false;

        constexpr Vertex vertices[]{
            {{-1.0f,  1.0f, 0.0f}, {0.0f, 0.0f}},
            {{ 1.0f,  1.0f, 0.0f}, {1.0f, 0.0f}},
            {{-1.0f, -1.0f, 0.0f}, {0.0f, 1.0f}},
            {{-1.0f, -1.0f, 0.0f}, {0.0f, 1.0f}},
            {{ 1.0f,  1.0f, 0.0f}, {1.0f, 0.0f}},
            {{ 1.0f, -1.0f, 0.0f}, {1.0f, 1.0f}}
        };
        D3D11_BUFFER_DESC buffer{};
        buffer.ByteWidth = sizeof(vertices);
        buffer.Usage = D3D11_USAGE_IMMUTABLE;
        buffer.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA initial{};
        initial.pSysMem = vertices;
        if (FAILED(device->CreateBuffer(&buffer, &initial, &m_vertexBuffer))) return false;

        D3D11_SAMPLER_DESC sampler{};
        sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampler.MaxLOD = D3D11_FLOAT32_MAX;
        if (FAILED(device->CreateSamplerState(&sampler, &m_sampler))) return false;
        m_initialized = true;
        if (m_deviceCallbackToken == 0)
        {
            m_deviceCallbackToken = m_core.RegisterDeviceResourceCallbacks(
                [this]
                {
                    ReleaseGpuObjects(false);
                    m_initialized = false;
                    m_width = m_height = 0;
                },
                [this](ID3D11Device*, std::uint64_t)
                {
                    return Initialize();
                });
            if (m_deviceCallbackToken == 0)
            {
                ReleaseGpuObjects(false);
                m_initialized = false;
                return false;
            }
        }
        return true;
    }

    bool D3D11VideoFramePresenter::CreateFrameTexture(std::uint32_t width, std::uint32_t height) noexcept
    {
        if (!m_core.IsReady() || width == 0 || height == 0 || width > 16384 || height > 16384)
            return false;
        D3D11_TEXTURE2D_DESC texture{};
        texture.Width = width;
        texture.Height = height;
        texture.MipLevels = 1;
        texture.ArraySize = 1;
        texture.Format = DXGI_FORMAT_B8G8R8X8_UNORM;
        texture.SampleDesc.Count = 1;
        texture.Usage = D3D11_USAGE_DEFAULT;
        texture.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> candidate;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
        if (FAILED(m_core.Device()->CreateTexture2D(&texture, nullptr, &candidate)) ||
            FAILED(m_core.Device()->CreateShaderResourceView(candidate.Get(), nullptr, &view)))
            return false;
        RetireObject(m_core.GpuLifetime(), m_shaderView, true);
        RetireObject(m_core.GpuLifetime(), m_frameTexture, true);
        m_frameTexture = std::move(candidate);
        m_shaderView = std::move(view);
        m_width = width;
        m_height = height;
        return true;
    }

    bool D3D11VideoFramePresenter::Upload(const Media::DecodedSample& frame) noexcept
    {
        if (!m_initialized || frame.kind != Media::DecoderStreamKind::Video ||
            frame.width == 0 || frame.height == 0 || frame.width > 16384 || frame.height > 16384 ||
            frame.strideBytes <= 0)
            return false;
        const std::uint64_t rowBytes = static_cast<std::uint64_t>(frame.width) * 4U;
        const std::uint64_t pitch = static_cast<std::uint32_t>(frame.strideBytes);
        const std::uint64_t required = pitch * frame.height;
        if (pitch < rowBytes || required > frame.data.size() ||
            required > (std::numeric_limits<UINT>::max)())
            return false;
        if (m_width != frame.width || m_height != frame.height || !m_frameTexture)
            if (!CreateFrameTexture(frame.width, frame.height)) return false;
        m_core.Context()->UpdateSubresource(m_frameTexture.Get(), 0, nullptr,
            frame.data.data(), static_cast<UINT>(pitch), 0);
        return true;
    }

    bool D3D11VideoFramePresenter::Render() noexcept
    {
        if (!m_initialized || !m_shaderView || !m_core.IsReady()) return false;
        auto* context = m_core.Context();
        constexpr UINT stride = sizeof(Vertex);
        constexpr UINT offset = 0;
        ID3D11ShaderResourceView* view = m_shaderView.Get();
        ID3D11SamplerState* sampler = m_sampler.Get();
        context->OMSetDepthStencilState(nullptr, 0);
        context->OMSetBlendState(nullptr, nullptr, 0xffffffff);
        context->IASetInputLayout(m_inputLayout.Get());
        context->IASetVertexBuffers(0, 1, m_vertexBuffer.GetAddressOf(), &stride, &offset);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(m_vertexShader.Get(), nullptr, 0);
        context->PSSetShader(m_pixelShader.Get(), nullptr, 0);
        context->PSSetShaderResources(0, 1, &view);
        context->PSSetSamplers(0, 1, &sampler);
        context->Draw(6, 0);
        context->OMSetDepthStencilState(m_core.DepthState(), 0);
        ID3D11ShaderResourceView* nullView = nullptr;
        context->PSSetShaderResources(0, 1, &nullView);
        return true;
    }

    void D3D11VideoFramePresenter::ReleaseGpuObjects(const bool deferUntilFence) noexcept
    {
        RetireObject(m_core.GpuLifetime(), m_shaderView, deferUntilFence);
        RetireObject(m_core.GpuLifetime(), m_frameTexture, deferUntilFence);
        RetireObject(m_core.GpuLifetime(), m_sampler, deferUntilFence);
        RetireObject(m_core.GpuLifetime(), m_vertexBuffer, deferUntilFence);
        RetireObject(m_core.GpuLifetime(), m_inputLayout, deferUntilFence);
        RetireObject(m_core.GpuLifetime(), m_pixelShader, deferUntilFence);
        RetireObject(m_core.GpuLifetime(), m_vertexShader, deferUntilFence);
    }

    void D3D11VideoFramePresenter::Shutdown() noexcept
    {
        if (m_core.Context() && !m_core.IsDeviceLost())
        {
            ID3D11ShaderResourceView* nullView = nullptr;
            m_core.Context()->PSSetShaderResources(0, 1, &nullView);
        }
        m_rowScratch.clear();
        ReleaseGpuObjects(!m_core.IsDeviceLost());
        m_width = m_height = 0;
        m_initialized = false;
        if (m_deviceCallbackToken != 0)
        {
            m_core.UnregisterDeviceResourceCallbacks(m_deviceCallbackToken);
            m_deviceCallbackToken = 0;
        }
    }
}
