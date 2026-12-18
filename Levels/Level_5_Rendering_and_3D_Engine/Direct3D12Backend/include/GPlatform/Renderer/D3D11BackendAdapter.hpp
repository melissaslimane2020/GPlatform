#pragma once
#include "GPlatform/Renderer/IRenderBackend.hpp"
#include "GPlatform/Renderer/D3D11RenderCore.hpp"
#include <unordered_map>
namespace GPlatform::Renderer {
class D3D11BackendAdapter final : public IRenderBackend {
public:
 explicit D3D11BackendAdapter(D3D11RenderCore& core) noexcept : m_core(core) {}
 ~D3D11BackendAdapter() override { Shutdown(); }
 [[nodiscard]] bool Initialize() noexcept override;
 [[nodiscard]] bool CreateBuffer(const BackendBufferDesc&, const void*, BackendResourceHandle*) noexcept override;
 [[nodiscard]] void* NativeResource(BackendResourceHandle) const noexcept override;
 [[nodiscard]] bool RetireResource(BackendResourceHandle) noexcept override;
 [[nodiscard]] bool Submit() noexcept override;
 [[nodiscard]] bool WaitIdle(std::uint32_t) noexcept override;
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
