#pragma once

#include <GPlatform/Renderer/Android/AndroidGraphicsBackendC.h>
#include <GPlatform/Renderer/Shaders/Android/AndroidShaderVariantSelector.hpp>
#include <GPlatform/Runtime/Android/AndroidGameSessionApi.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GPlatform::Runtime::Android {

enum class AndroidShaderLoadError : std::uint8_t {
    None,
    InvalidAssetApi,
    InvalidDescriptor,
    UnsupportedBackend,
    DeviceIncompatible,
    InvalidAssetPath,
    AssetOpenFailed,
    AssetSizeMismatch,
    AssetReadFailed,
    RendererRejectedModule
};

struct AndroidShaderArtifactDescriptor {
    std::string_view id;
    std::string_view backend;
    std::string_view assetPath;
    std::string_view targetEnvironment;
    std::string_view spirvVersion;
    std::string_view stage;
    std::string_view entryPoint;
    std::string_view engineShaderAbiVersion;
    std::string_view interfaceHash;
    std::string_view sha256;
    std::uint64_t sizeBytes{0};
    std::span<const std::string_view> requiredCapabilities;
};

class IAndroidVulkanShaderModuleDevice {
public:
    virtual ~IAndroidVulkanShaderModuleDevice() = default;
    [[nodiscard]] virtual bool CreateShaderModule(
        const void* bytes, std::uint32_t byteCount, const char* targetEnvironment,
        const char* expectedSha256, std::uint64_t* moduleHandle,
        char* diagnostic, std::uint32_t diagnosticCapacity,
        std::uint32_t* requiredBytes) noexcept = 0;
    virtual void DestroyShaderModule(std::uint64_t moduleHandle) noexcept = 0;
};

class AndroidRendererShaderModuleDevice final : public IAndroidVulkanShaderModuleDevice {
public:
    explicit AndroidRendererShaderModuleDevice(GpAndroidRendererHandle renderer) noexcept
        : m_renderer(renderer) {}

    [[nodiscard]] bool CreateShaderModule(
        const void* bytes, std::uint32_t byteCount, const char* targetEnvironment,
        const char* expectedSha256, std::uint64_t* moduleHandle,
        char* diagnostic, std::uint32_t diagnosticCapacity,
        std::uint32_t* requiredBytes) noexcept override {
        return m_renderer && gplatform_android_renderer_create_vulkan_shader_module(
            m_renderer, bytes, byteCount, targetEnvironment, expectedSha256, moduleHandle,
            diagnostic, diagnosticCapacity, requiredBytes) != 0;
    }

    void DestroyShaderModule(std::uint64_t moduleHandle) noexcept override {
        if (m_renderer && moduleHandle)
            gplatform_android_renderer_destroy_vulkan_shader_module(m_renderer, moduleHandle);
    }

private:
    GpAndroidRendererHandle m_renderer{nullptr};
};

class LoadedAndroidShaderModule final {
public:
    LoadedAndroidShaderModule() noexcept = default;
    ~LoadedAndroidShaderModule() { Reset(); }

    LoadedAndroidShaderModule(const LoadedAndroidShaderModule&) = delete;
    LoadedAndroidShaderModule& operator=(const LoadedAndroidShaderModule&) = delete;

    LoadedAndroidShaderModule(LoadedAndroidShaderModule&& other) noexcept
        : m_device(std::exchange(other.m_device, nullptr)),
          m_handle(std::exchange(other.m_handle, 0)) {}

    LoadedAndroidShaderModule& operator=(LoadedAndroidShaderModule&& other) noexcept {
        if (this != &other) {
            Reset();
            m_device = std::exchange(other.m_device, nullptr);
            m_handle = std::exchange(other.m_handle, 0);
        }
        return *this;
    }

    [[nodiscard]] bool IsValid() const noexcept { return m_device != nullptr && m_handle != 0; }
    [[nodiscard]] std::uint64_t Handle() const noexcept { return m_handle; }

    void Reset() noexcept {
        if (m_device && m_handle) m_device->DestroyShaderModule(m_handle);
        m_device = nullptr;
        m_handle = 0;
    }

private:
    friend bool LoadAndroidVulkanShaderModule(
        const GpAndroidAssetApiV1&, void*, IAndroidVulkanShaderModuleDevice&,
        const AndroidShaderArtifactDescriptor&,
        const GPlatform::Renderer::Shaders::Android::ShaderDeviceProfile&,
        LoadedAndroidShaderModule&, AndroidShaderLoadError&,
        char*, std::size_t) noexcept;

    LoadedAndroidShaderModule(IAndroidVulkanShaderModuleDevice& device,
                              std::uint64_t handle) noexcept
        : m_device(&device), m_handle(handle) {}

    IAndroidVulkanShaderModuleDevice* m_device{nullptr};
    std::uint64_t m_handle{0};
};

namespace detail {
inline void CopyAndroidShaderDiagnostic(std::string_view message,
                                        char* destination,
                                        std::size_t capacity) noexcept {
    if (!destination || capacity == 0) return;
    const auto count = std::min(message.size(), capacity - 1);
    if (count) std::memcpy(destination, message.data(), count);
    destination[count] = '\0';
}

inline bool IsSafeShaderAssetPath(std::string_view path) noexcept {
    if (path.empty() || path.size() > 1024 || path.front() == '/' ||
        path.find('\\') != std::string_view::npos ||
        path.find(':') != std::string_view::npos ||
        path.find('\0') != std::string_view::npos) return false;
    std::size_t begin = 0;
    while (begin <= path.size()) {
        const auto end = path.find('/', begin);
        const auto part = path.substr(begin, end == std::string_view::npos
            ? path.size() - begin : end - begin);
        if (part.empty() || part == "." || part == "..") return false;
        for (const unsigned char ch : part)
            if (ch < 0x20 || ch == 0x7f) return false;
        if (end == std::string_view::npos) break;
        begin = end + 1;
    }
    return path.starts_with("shaders/");
}

struct AndroidAssetCloser {
    const GpAndroidAssetApiV1* api{nullptr};
    void operator()(void* asset) const noexcept {
        if (api && api->close && asset) api->close(asset);
    }
};
} // namespace detail

// Loads one already-selected Vulkan artifact from the Level 2 Android asset provider.
// The Level 5 renderer performs the final SHA-256 and SPIR-V/device-target validation.
// The returned module must be destroyed before its renderer/device is destroyed.
[[nodiscard]] inline bool LoadAndroidVulkanShaderModule(
    const GpAndroidAssetApiV1& assetApi,
    void* assetStore,
    IAndroidVulkanShaderModuleDevice& device,
    const AndroidShaderArtifactDescriptor& artifact,
    const GPlatform::Renderer::Shaders::Android::ShaderDeviceProfile& deviceProfile,
    LoadedAndroidShaderModule& output,
    AndroidShaderLoadError& error,
    char* diagnostic = nullptr,
    std::size_t diagnosticCapacity = 0) noexcept {
    using namespace GPlatform::Renderer::Shaders::Android;
    error = AndroidShaderLoadError::None;
    detail::CopyAndroidShaderDiagnostic("", diagnostic, diagnosticCapacity);

    const auto fail = [&](AndroidShaderLoadError code, std::string_view message) noexcept {
        error = code;
        detail::CopyAndroidShaderDiagnostic(message, diagnostic, diagnosticCapacity);
        return false;
    };

    if (assetApi.struct_size < sizeof(GpAndroidAssetApiV1) ||
        assetApi.abi_version != GPLATFORM_ANDROID_ASSET_API_V1 ||
        !assetApi.open || !assetApi.size || !assetApi.read || !assetApi.close ||
        !assetStore) {
        return fail(AndroidShaderLoadError::InvalidAssetApi,
                    "Level 2 Android asset API is incomplete or has an unsupported ABI.");
    }

    if (artifact.backend != "vulkan")
        return fail(AndroidShaderLoadError::UnsupportedBackend,
                    "Only validated Vulkan SPIR-V artifacts can be loaded by this module loader.");
    if (!detail::IsSafeShaderAssetPath(artifact.assetPath))
        return fail(AndroidShaderLoadError::InvalidAssetPath,
                    "Shader asset path must remain inside the packaged shaders/ directory.");
    constexpr std::string_view pathPrefix = "shaders/";
    constexpr std::string_view pathSuffix = ".spv";
    const bool pathMatchesId = artifact.id.size() <= 128 &&
        artifact.assetPath.size() == pathPrefix.size() + artifact.id.size() + pathSuffix.size() &&
        artifact.assetPath.substr(0, pathPrefix.size()) == pathPrefix &&
        artifact.assetPath.substr(pathPrefix.size(), artifact.id.size()) == artifact.id &&
        artifact.assetPath.substr(pathPrefix.size() + artifact.id.size()) == pathSuffix;
    if (!IsStableShaderId(artifact.id) || !pathMatchesId || !IsSha256Hex(artifact.sha256) ||
        artifact.sizeBytes < 20 || artifact.sizeBytes > 16u * 1024u * 1024u ||
        artifact.sizeBytes % 4u != 0 ||
        artifact.targetEnvironment.empty() || artifact.spirvVersion.empty() ||
        artifact.stage.empty() || !IsIdentifier(artifact.entryPoint) ||
        artifact.engineShaderAbiVersion.empty() || !IsSha256Hex(artifact.interfaceHash)) {
        return fail(AndroidShaderLoadError::InvalidDescriptor,
                    "Vulkan shader artifact descriptor is incomplete or violates the runtime limits.");
    }

    const ShaderVariantDescriptor variant{
        artifact.id, ShaderBackend::Vulkan, artifact.targetEnvironment,
        artifact.spirvVersion, {}, artifact.stage, artifact.entryPoint,
        artifact.engineShaderAbiVersion, artifact.interfaceHash,
        artifact.requiredCapabilities
    };
    const auto selection = CheckShaderVariant(variant, deviceProfile);
    if (selection != ShaderSelectionError::None)
        return fail(AndroidShaderLoadError::DeviceIncompatible,
                    "Vulkan shader artifact is incompatible with the active device profile or Level 5 ABI.");

    void* asset = assetApi.open(assetStore, std::string(artifact.assetPath).c_str());
    if (!asset)
        return fail(AndroidShaderLoadError::AssetOpenFailed,
                    "The packaged Vulkan shader asset could not be opened.");

    struct AssetGuard {
        const GpAndroidAssetApiV1& api;
        void* handle;
        ~AssetGuard() { if (handle) api.close(handle); }
    } assetGuard{assetApi, asset};

    const auto actualSize = assetApi.size(asset);
    if (actualSize < 0 || static_cast<std::uint64_t>(actualSize) != artifact.sizeBytes)
        return fail(AndroidShaderLoadError::AssetSizeMismatch,
                    "Packaged shader asset size does not match the export manifest.");

    try {
        std::vector<std::byte> bytes(static_cast<std::size_t>(artifact.sizeBytes));
        std::size_t offset = 0;
        while (offset < bytes.size()) {
            const auto remaining = bytes.size() - offset;
            const auto read = assetApi.read(asset, bytes.data() + offset,
                                            static_cast<std::uint64_t>(remaining));
            if (read <= 0 || static_cast<std::uint64_t>(read) > remaining)
                return fail(AndroidShaderLoadError::AssetReadFailed,
                            "The packaged shader asset ended early or returned an invalid read length.");
            offset += static_cast<std::size_t>(read);
        }

        std::array<char, 1024> rendererDiagnostic{};
        std::uint32_t requiredBytes = 0;
        std::uint64_t moduleHandle = 0;
        const bool created = device.CreateShaderModule(bytes.data(),
            static_cast<std::uint32_t>(bytes.size()),
            std::string(artifact.targetEnvironment).c_str(),
            std::string(artifact.sha256).c_str(),
            &moduleHandle, rendererDiagnostic.data(),
            static_cast<std::uint32_t>(rendererDiagnostic.size()), &requiredBytes);
        if (!created || moduleHandle == 0) {
            if (moduleHandle != 0) device.DestroyShaderModule(moduleHandle);
            const auto message = rendererDiagnostic[0]
                ? std::string_view(rendererDiagnostic.data())
                : std::string_view("Level 5 rejected Vulkan shader module creation.");
            return fail(AndroidShaderLoadError::RendererRejectedModule, message);
        }

        output = LoadedAndroidShaderModule(device, moduleHandle);
        return true;
    } catch (...) {
        return fail(AndroidShaderLoadError::AssetReadFailed,
                    "Unable to allocate the bounded Vulkan shader artifact buffer.");
    }
}

} // namespace GPlatform::Runtime::Android
