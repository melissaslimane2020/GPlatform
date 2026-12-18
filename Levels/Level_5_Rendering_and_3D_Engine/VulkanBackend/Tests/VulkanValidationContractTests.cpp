#include <GPlatform/Renderer/Android/AndroidGraphicsBackend.hpp>
#include <GPlatform/Renderer/Android/AndroidGraphicsBackendC.h>
#include <cstdlib>
#include <iostream>

using namespace GPlatform::Renderer::Android;

int main() {
    AndroidGraphicsBackend backend;
    auto status = backend.ValidationStatus();
    if (status.requestedMode != VulkanValidationDisabled || status.layerEnabled) return EXIT_FAILURE;

    VulkanValidationConfig config{};
    config.mode = VulkanValidationCore | VulkanValidationSynchronization;
    config.requireLayer = false;
    config.requireRequestedFeatures = false;
    config.enableDebugUtils = true;
    if (!backend.ConfigureValidation(config)) return EXIT_FAILURE;
    status = backend.ValidationStatus();
    if (status.requestedMode != config.mode || status.layerEnabled) return EXIT_FAILURE;

    VulkanValidationConfig invalid{};
    invalid.mode = 1u << 31;
    if (backend.ConfigureValidation(invalid)) return EXIT_FAILURE;

    VulkanValidationConfig requiredButDisabled{};
    requiredButDisabled.requireLayer = true;
    if (backend.ConfigureValidation(requiredButDisabled)) return EXIT_FAILURE;

    backend.Shutdown();
    if (!backend.ConfigureValidation(config)) return EXIT_FAILURE;

    GpAndroidRendererHandle handle = gplatform_android_renderer_create();
    if (!handle) return EXIT_FAILURE;
    GpAndroidVulkanValidationConfigV1 cConfig{};
    cConfig.struct_size = sizeof(cConfig);
    cConfig.abi_version = GPLATFORM_ANDROID_VULKAN_VALIDATION_ABI_V1;
    cConfig.mode = VulkanValidationCore;
    cConfig.enable_debug_utils = 1;
    if (!gplatform_android_renderer_configure_validation(handle, &cConfig)) {
        gplatform_android_renderer_destroy(handle);
        return EXIT_FAILURE;
    }
    GpAndroidVulkanValidationStatusV1 cStatus{};
    cStatus.struct_size = sizeof(cStatus);
    cStatus.abi_version = GPLATFORM_ANDROID_VULKAN_VALIDATION_ABI_V1;
    if (!gplatform_android_renderer_get_validation_status(handle, &cStatus) ||
        cStatus.requested_mode != VulkanValidationCore ||
        cStatus.abi_version != GPLATFORM_ANDROID_VULKAN_VALIDATION_ABI_V1) {
        gplatform_android_renderer_destroy(handle);
        return EXIT_FAILURE;
    }
    char message[16]{};
    std::uint32_t requiredBytes = 0;
    if (gplatform_android_renderer_pop_validation_message(handle, message,
            sizeof(message), &requiredBytes) != 0) {
        gplatform_android_renderer_destroy(handle);
        return EXIT_FAILURE;
    }
    gplatform_android_renderer_destroy(handle);
    std::cout << "Android Vulkan validation configuration contract passed\n";
    return EXIT_SUCCESS;
}
