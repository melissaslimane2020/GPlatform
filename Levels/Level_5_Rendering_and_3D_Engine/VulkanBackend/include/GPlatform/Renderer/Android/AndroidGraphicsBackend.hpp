#pragma once
#if !defined(__ANDROID__)
#error "AndroidGraphicsBackend is an Android NDK-only backend."
#endif
#include <cstdint>
#include <memory>
#include <string>
struct ANativeWindow;
namespace GPlatform::Renderer::Android {
enum class GraphicsApi : std::uint8_t { None, Vulkan, OpenGLES };
// Validation layer contract placeholder.
struct GraphicsCapabilities {
 GraphicsApi api{GraphicsApi::None};
 std::uint32_t majorVersion{0}, minorVersion{0};
 bool presentation{false};
 bool transferClear{false};
};
class AndroidGraphicsBackend final {
public:
 AndroidGraphicsBackend() noexcept;
 ~AndroidGraphicsBackend();
 AndroidGraphicsBackend(const AndroidGraphicsBackend&) = delete;
 AndroidGraphicsBackend& operator=(const AndroidGraphicsBackend&) = delete;
 [[nodiscard]] bool Initialize(ANativeWindow* window, bool preferVulkan = true) noexcept;
 [[nodiscard]] bool Resize(ANativeWindow* window) noexcept;
 [[nodiscard]] bool PresentClear(float red, float green, float blue, float alpha = 1.0f) noexcept;
 void Shutdown() noexcept;
 [[nodiscard]] GraphicsApi Api() const noexcept;
 [[nodiscard]] GraphicsCapabilities Capabilities() const noexcept;
 [[nodiscard]] const std::string& LastError() const noexcept;
private:
 struct Impl;
 std::unique_ptr<Impl> m_impl;
};
}
