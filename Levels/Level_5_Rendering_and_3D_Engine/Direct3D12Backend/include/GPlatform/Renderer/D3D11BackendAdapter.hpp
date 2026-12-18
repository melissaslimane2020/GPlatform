#pragma once

#include "GPlatform/Renderer/IRenderBackend.hpp"
#include "GPlatform/Renderer/D3D11RenderCore.hpp"

#include <unordered_map>

namespace GPlatform::Renderer
{
    // Adapts the existing shared D3D11 core to the backend-neutral contract.
    // The core remains externally owned and must outlive this adapter.
    class D3D11BackendAdapter final : public IRenderBackend
    {
    public:
        explicit D3D11BackendAdapter(D3D11RenderCore& core) noexcept : m_core(core) {}
        ~D3D11BackendAdapter() override { Shutdown(); }

        [[nodiscard]] bool Initialize() noexcept override;
        [[nodiscard]] bool CreateBuffer(const BackendBufferDesc& description,
            const void* initialData, BackendResourceHandle* output) noexcept override;
        [[nodiscard]] bool RetireResource(BackendResourceHandle handle) noexcept override;
        [[nodiscard]] bool Submit() noexcept override;
        [[nodiscard]] bool WaitIdle(std::uint32_t timeoutMilliseconds) noexcept override;
        void Shutdown() noexcept override;
        [[nodiscard]] bool IsReady() const noexcept override;
        [[nodiscard]] RenderBackendApi Api() const noexcept override { return RenderBackendApi::Direct3D11; }
        [[nodiscard]] std::uint64_t DeviceGeneration() const noexcept override { return m_core.DeviceGeneration(); }

    private:
        D3D11RenderCore& m_core;
        std::unordered_map<std::uint64_t, Microsoft::WRL::ComPtr<ID3D11Buffer>> m_buffers;
        std::uint64_t m_nextId = 1;
        bool m_initialized = false;
    };
}
