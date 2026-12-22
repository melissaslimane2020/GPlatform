#pragma once
#if !defined(__ANDROID__)
#error "AndroidGraphicsBackend is an Android NDK-only backend."
#endif
#include <cstdint>
#include <cstddef>
#include <memory>
#include <string>
struct ANativeWindow;
namespace GPlatform::Renderer::Android {
enum class GraphicsApi : std::uint8_t { None, Vulkan, OpenGLES };
enum VulkanValidationMode : std::uint32_t {
 VulkanValidationDisabled = 0,
 VulkanValidationCore = 1u << 0,
 VulkanValidationBestPractices = 1u << 1,
 VulkanValidationSynchronization = 1u << 2,
 VulkanValidationGpuAssisted = 1u << 3
};
struct VulkanValidationConfig {
 std::uint32_t mode{VulkanValidationDisabled};
 bool requireLayer{false};
 bool requireRequestedFeatures{false};
 bool enableDebugUtils{false};
};
struct VulkanValidationStatus {
 std::uint32_t requestedMode{VulkanValidationDisabled};
 bool layerEnumerated{false};
 bool layerEnabled{false};
 bool debugUtilsEnabled{false};
 bool validationFeaturesEnabled{false};
 bool gpuAssistedRequested{false};
 bool gpuAssistedConfigured{false};
 std::uint64_t errorCount{0};
 std::uint64_t warningCount{0};
 std::uint64_t droppedMessageCount{0};
};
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
 [[nodiscard]] bool CompileOpenGLESProgram(const char* vertexSource, std::size_t vertexBytes,
     const char* fragmentSource, std::size_t fragmentBytes, const char* expectedVertexSha256,
     const char* expectedFragmentSha256, std::uint64_t* programHandle,
     char* diagnostic, std::uint32_t diagnosticCapacity, std::uint32_t* requiredBytes) noexcept;
 void DestroyOpenGLESProgram(std::uint64_t programHandle) noexcept;
 [[nodiscard]] bool CreateVulkanShaderModule(const void* spirvBytes, std::size_t byteCount,
     const char* targetEnvironment, const char* expectedSha256, std::uint64_t* moduleHandle, char* diagnostic,
     std::uint32_t diagnosticCapacity, std::uint32_t* requiredBytes) noexcept;
 void DestroyVulkanShaderModule(std::uint64_t moduleHandle) noexcept;
 // Mesh upload copies CPU data into device-local Vulkan vertex/index buffers via a host-visible staging allocation.
 // indexElementSize must be 2 (uint16) or 4 (uint32); vertexBytes must equal vertexCount * vertexStride.
 [[nodiscard]] bool CreateVulkanMesh(const void* vertices, std::size_t vertexBytes,
     std::uint32_t vertexCount, std::uint32_t vertexStride, const void* indices,
     std::size_t indexBytes, std::uint32_t indexCount, std::uint32_t indexElementSize,
     std::uint64_t* meshHandle) noexcept;
 // commandBuffer must be recording and have a compatible graphics pipeline bound.
 [[nodiscard]] bool RecordVulkanMeshDraw(void* commandBuffer, std::uint64_t meshHandle,
     std::uint32_t instanceCount = 1) noexcept;
 void DestroyVulkanMesh(std::uint64_t meshHandle) noexcept;
 void Shutdown() noexcept;
 [[nodiscard]] GraphicsApi Api() const noexcept;
 [[nodiscard]] GraphicsCapabilities Capabilities() const noexcept;
 [[nodiscard]] const std::string& LastError() const noexcept;
 [[nodiscard]] bool ConfigureValidation(const VulkanValidationConfig& config) noexcept;
 [[nodiscard]] VulkanValidationStatus ValidationStatus() const noexcept;
 [[nodiscard]] bool TryPopValidationMessage(char* destination, std::uint32_t capacity,
                                             std::uint32_t* requiredBytes) noexcept;
private:
 struct Impl;
 std::unique_ptr<Impl> m_impl;
};
}
