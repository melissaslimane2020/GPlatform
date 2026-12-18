#pragma once
#include <cstddef>
#include <cstdint>
namespace GPlatform::Renderer {
enum class RenderBackendApi : std::uint8_t { Direct3D11, Direct3D12 };
struct BackendBufferDesc { std::size_t size = 0; };
struct BackendResourceHandle {
 std::uint64_t id = 0; std::uint64_t generation = 0;
 [[nodiscard]] explicit operator bool() const noexcept { return id != 0; }
};
// Shared minimum contract. NativeResource is borrowed and valid until retirement/device loss.
class IRenderBackend {
public:
 virtual ~IRenderBackend() = default;
 IRenderBackend(const IRenderBackend&) = delete;
 IRenderBackend& operator=(const IRenderBackend&) = delete;
 [[nodiscard]] virtual bool Initialize() noexcept = 0;
 [[nodiscard]] virtual bool CreateBuffer(const BackendBufferDesc&, const void*, BackendResourceHandle*) noexcept = 0;
 [[nodiscard]] virtual void* NativeResource(BackendResourceHandle) const noexcept = 0;
 [[nodiscard]] virtual bool RetireResource(BackendResourceHandle) noexcept = 0;
 [[nodiscard]] virtual bool Submit() noexcept = 0;
 [[nodiscard]] virtual bool WaitIdle(std::uint32_t timeoutMilliseconds) noexcept = 0;
 virtual void Shutdown() noexcept = 0;
 [[nodiscard]] virtual bool IsReady() const noexcept = 0;
 [[nodiscard]] virtual RenderBackendApi Api() const noexcept = 0;
 [[nodiscard]] virtual std::uint64_t DeviceGeneration() const noexcept = 0;
protected:
 IRenderBackend() = default;
};
}
