#include <GPlatform/Renderer/Android/AndroidGraphicsBackend.hpp>
#include <GPlatform/Renderer/Android/AndroidGraphicsBackendC.h>
#include <AndroidShaderVariantSelector.hpp>
#include <array>
#include <cstring>
#include <cstdlib>
#include <iostream>

using namespace GPlatform::Renderer::Android;

int main() {
    using namespace GPlatform::Renderer::Shaders::Android;
    constexpr std::string_view interfaceHash = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    constexpr std::array<std::string_view, 1> requiredCapabilities{"shaderInt16"};
    constexpr std::array<std::string_view, 2> availableCapabilities{"shaderInt16", "shaderFloat16"};
    const ShaderVariantDescriptor vulkanVariant{
        "pbr_vertex", ShaderBackend::Vulkan, "vulkan1.1", "spv1.3", "",
        "vert", "main", "renderer-abi-v1", interfaceHash, requiredCapabilities};
    const ShaderDeviceProfile vulkanDevice{
        ShaderBackend::Vulkan, 1, 1, "renderer-abi-v1", interfaceHash, availableCapabilities};
    const auto selectedVulkan = SelectShaderVariant(
        std::span<const ShaderVariantDescriptor>(&vulkanVariant, 1), vulkanDevice);
    if (selectedVulkan.variant != &vulkanVariant || selectedVulkan.error != ShaderSelectionError::None) {
        return EXIT_FAILURE;
    }
    const ShaderDeviceProfile olderVulkan{
        ShaderBackend::Vulkan, 1, 0, "renderer-abi-v1", interfaceHash, availableCapabilities};
    if (CheckShaderVariant(vulkanVariant, olderVulkan) != ShaderSelectionError::DeviceApiTooOld) {
        return EXIT_FAILURE;
    }
    constexpr std::array<std::string_view, 1> missingCapabilities{"shaderInt64"};
    const ShaderDeviceProfile limitedVulkan{
        ShaderBackend::Vulkan, 1, 1, "renderer-abi-v1", interfaceHash, missingCapabilities};
    if (CheckShaderVariant(vulkanVariant, limitedVulkan) != ShaderSelectionError::MissingCapability) {
        return EXIT_FAILURE;
    }
    const ShaderDeviceProfile wrongAbi{
        ShaderBackend::Vulkan, 1, 1, "renderer-abi-v2", interfaceHash, availableCapabilities};
    if (CheckShaderVariant(vulkanVariant, wrongAbi) != ShaderSelectionError::ShaderAbiMismatch) {
        return EXIT_FAILURE;
    }
    constexpr std::string_view wrongInterfaceHash = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
    const ShaderDeviceProfile wrongInterface{
        ShaderBackend::Vulkan, 1, 1, "renderer-abi-v1", wrongInterfaceHash, availableCapabilities};
    if (CheckShaderVariant(vulkanVariant, wrongInterface) != ShaderSelectionError::InterfaceHashMismatch) {
        return EXIT_FAILURE;
    }
    if (SelectShaderVariant(std::span<const ShaderVariantDescriptor>{}, vulkanDevice).error !=
        ShaderSelectionError::EmptyCandidateSet) {
        return EXIT_FAILURE;
    }
    const ShaderVariantDescriptor glesVariant{
        "basic_vertex", ShaderBackend::OpenGLES, "opengles3.0", "", "300 es",
        "vert", "main", "renderer-abi-v1", interfaceHash, {}};
    const ShaderDeviceProfile glesDevice{
        ShaderBackend::OpenGLES, 3, 0, "renderer-abi-v1", interfaceHash, {}};
    const auto selectedGles = SelectShaderVariant(
        std::span<const ShaderVariantDescriptor>(&glesVariant, 1), glesDevice);
    if (selectedGles.variant != nullptr || selectedGles.error != ShaderSelectionError::InterfaceContractUnavailable) {
        return EXIT_FAILURE;
    }
    AndroidGraphicsBackend backend;
    const std::array<float, 9> meshVertices{
        0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f};
    const std::array<std::uint16_t, 3> meshIndices{0, 1, 2};
    std::uint64_t meshHandle = 77;
    if (backend.CreateVulkanMesh(meshVertices.data(), sizeof(meshVertices), 3, 3u * sizeof(float),
            meshIndices.data(), sizeof(meshIndices), 3, sizeof(std::uint16_t), &meshHandle) ||
        meshHandle != 0 || backend.LastError().find("initialized Vulkan backend") == std::string::npos) {
        return EXIT_FAILURE;
    }
    if (backend.RecordVulkanMeshDraw(nullptr, 1) || backend.LastError().empty()) return EXIT_FAILURE;
    backend.DestroyVulkanMesh(1); // Unknown handles are an idempotent no-op.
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

    if (gplatform_android_renderer_shader_runtime_abi_version() != GPLATFORM_ANDROID_SHADER_RUNTIME_ABI_V1) return EXIT_FAILURE;
    GpAndroidRendererHandle handle = gplatform_android_renderer_create();
    if (!handle) return EXIT_FAILURE;
    meshHandle = 88;
    if (gplatform_android_renderer_create_vulkan_mesh(handle, meshVertices.data(),
            static_cast<std::uint32_t>(sizeof(meshVertices)), 3,
            static_cast<std::uint32_t>(3u * sizeof(float)), meshIndices.data(),
            static_cast<std::uint32_t>(sizeof(meshIndices)), 3,
            static_cast<std::uint32_t>(sizeof(std::uint16_t)), &meshHandle) != 0 ||
        meshHandle != 0) {
        gplatform_android_renderer_destroy(handle);
        return EXIT_FAILURE;
    }
    if (gplatform_android_renderer_record_vulkan_mesh_draw(handle, nullptr, 1, 1) != 0) {
        gplatform_android_renderer_destroy(handle);
        return EXIT_FAILURE;
    }
    gplatform_android_renderer_destroy_vulkan_mesh(handle, 1);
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
    char shaderDiagnostic[256]{};
    std::uint32_t shaderDiagnosticBytes = 0;
    const char vertexSource[] = "#version 300 es\nvoid main() { gl_Position = vec4(0.0); }\n";
    const char fragmentSource[] = "#version 300 es\nprecision mediump float;\nout vec4 color;\nvoid main() { color = vec4(1.0); }\n";
    std::uint64_t glesProgram = 99;
    if (gplatform_android_renderer_create_gles_program(handle, vertexSource,
            static_cast<std::uint32_t>(sizeof(vertexSource) - 1), fragmentSource,
            static_cast<std::uint32_t>(sizeof(fragmentSource) - 1),
            "2bde142ac6851b0e10c2a7e314921efa839f528c267d67fefba5d3f58e80f6a7",
            "24e525b03a2f2dd9563a7db7001d0e0ff288f35d0396e5ffb8346f197294b771", &glesProgram,
            shaderDiagnostic, sizeof(shaderDiagnostic), &shaderDiagnosticBytes) != 0 ||
        glesProgram != 0 || shaderDiagnosticBytes == 0 ||
        std::strstr(shaderDiagnostic, "initialized OpenGL ES backend") == nullptr) {
        gplatform_android_renderer_destroy(handle);
        return EXIT_FAILURE;
    }
    const std::uint32_t invalidSpirv[5] = {};
    std::uint64_t shaderModule = 99;
    if (gplatform_android_renderer_create_vulkan_shader_module(handle, invalidSpirv,
            sizeof(invalidSpirv), "vulkan1.1",
            "de47c9b27eb8d300dbb5f2c353e632c393262cf06340c4fa7f1b40c4cbd36f90", &shaderModule, shaderDiagnostic,
            sizeof(shaderDiagnostic), &shaderDiagnosticBytes) != 0 ||
        shaderModule != 0 || shaderDiagnosticBytes == 0 ||
        std::strstr(shaderDiagnostic, "initialized Vulkan backend") == nullptr) {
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
    std::cout << "Android renderer shader and validation contracts passed\n";
    return EXIT_SUCCESS;
}
