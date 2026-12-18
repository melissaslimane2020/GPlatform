#include <GPlatform/Runtime/Android/AndroidVulkanRendererHostAdapter.hpp>
#include <cstdlib>
#include <iostream>

using namespace GPlatform::Runtime::Android;

int main() {
    AndroidVulkanRendererHostAdapter renderer;
    if (!renderer.IsValid()) return EXIT_FAILURE;
    AndroidVulkanValidationProfile profile{};
    profile.mode = AndroidVulkanValidationCore | AndroidVulkanValidationSynchronization;
    profile.requireLayer = false;
    profile.enableDebugUtils = true;
    if (!renderer.ConfigureVulkanValidation(profile)) return EXIT_FAILURE;

    GpAndroidVulkanValidationStatusV1 status{};
    if (!renderer.GetValidationStatus(status) ||
        status.requested_mode != profile.mode ||
        status.abi_version != GPLATFORM_ANDROID_VULKAN_VALIDATION_ABI_V1 ||
        (status.flags & GPLATFORM_ANDROID_VULKAN_VALIDATION_LAYER_ENABLED) != 0) {
        return EXIT_FAILURE;
    }

    AndroidVulkanValidationProfile invalid{};
    invalid.mode = 1u << 31;
    if (renderer.ConfigureVulkanValidation(invalid)) return EXIT_FAILURE;

    char message[64]{};
    std::uint32_t required = 0;
    if (renderer.TryPopValidationMessage(message, sizeof(message), &required)) return EXIT_FAILURE;
    std::cout << "Level 6 to Level 5 Vulkan validation adapter contract passed\n";
    return EXIT_SUCCESS;
}
