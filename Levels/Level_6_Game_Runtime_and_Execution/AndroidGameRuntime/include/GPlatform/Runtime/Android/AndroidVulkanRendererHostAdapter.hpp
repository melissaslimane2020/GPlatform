#pragma once
#include "GPlatform/Runtime/Android/AndroidHostCoordinator.hpp"
#include <GPlatform/Renderer/Android/AndroidGraphicsBackendC.h>

namespace GPlatform::Runtime::Android {

class AndroidVulkanRendererHostAdapter final : public IAndroidRendererHost {
public:
    AndroidVulkanRendererHostAdapter() noexcept
        : m_handle(gplatform_android_renderer_create()) {}

    ~AndroidVulkanRendererHostAdapter() override {
        if (m_handle) {
            if (m_attached) gplatform_android_renderer_detach_window(m_handle);
            gplatform_android_renderer_destroy(m_handle);
        }
    }

    AndroidVulkanRendererHostAdapter(const AndroidVulkanRendererHostAdapter&) = delete;
    AndroidVulkanRendererHostAdapter& operator=(const AndroidVulkanRendererHostAdapter&) = delete;

    [[nodiscard]] bool IsValid() const noexcept { return m_handle != nullptr; }

    [[nodiscard]] bool ConfigureVulkanValidation(
        const AndroidVulkanValidationProfile& profile) noexcept override {
        if (!m_handle || m_attached) return false;
        GpAndroidVulkanValidationConfigV1 config{};
        config.struct_size = sizeof(config);
        config.abi_version = GPLATFORM_ANDROID_VULKAN_VALIDATION_ABI_V1;
        config.mode = profile.mode;
        config.require_layer = profile.requireLayer ? 1u : 0u;
        config.require_requested_features = profile.requireRequestedFeatures ? 1u : 0u;
        config.enable_debug_utils = profile.enableDebugUtils ? 1u : 0u;
        return gplatform_android_renderer_configure_validation(m_handle, &config) != 0;
    }

    [[nodiscard]] bool AttachWindow(void* nativeWindow, std::uint64_t) noexcept override {
        if (!m_handle || !nativeWindow || m_attached) return false;
        m_attached = gplatform_android_renderer_attach_window(
            m_handle, static_cast<ANativeWindow*>(nativeWindow), 1) != 0;
        return m_attached;
    }

    void DetachWindow(std::uint64_t) noexcept override {
        if (m_handle && m_attached) {
            gplatform_android_renderer_detach_window(m_handle);
            m_attached = false;
        }
    }

    [[nodiscard]] bool ResizeWindow(void* nativeWindow) noexcept override {
        return m_handle && m_attached && nativeWindow &&
            gplatform_android_renderer_resize(
                m_handle, static_cast<ANativeWindow*>(nativeWindow)) != 0;
    }

    [[nodiscard]] bool RenderFrame() noexcept override {
        return m_handle && m_attached &&
            gplatform_android_renderer_present_clear(m_handle, 0.02f, 0.03f, 0.05f, 1.0f) != 0;
    }

    [[nodiscard]] bool GetValidationStatus(
        GpAndroidVulkanValidationStatusV1& status) const noexcept {
        if (!m_handle) return false;
        status = {};
        status.struct_size = sizeof(status);
        status.abi_version = GPLATFORM_ANDROID_VULKAN_VALIDATION_ABI_V1;
        return gplatform_android_renderer_get_validation_status(m_handle, &status) != 0;
    }

    [[nodiscard]] bool TryPopValidationMessage(
        char* destination, std::uint32_t capacity, std::uint32_t* requiredBytes) noexcept {
        return m_handle && gplatform_android_renderer_pop_validation_message(
            m_handle, destination, capacity, requiredBytes) != 0;
    }

    [[nodiscard]] const char* LastError() const noexcept {
        return m_handle ? gplatform_android_renderer_last_error(m_handle) : "renderer creation failed";
    }

private:
    GpAndroidRendererHandle m_handle{nullptr};
    bool m_attached{false};
};

} // namespace GPlatform::Runtime::Android
