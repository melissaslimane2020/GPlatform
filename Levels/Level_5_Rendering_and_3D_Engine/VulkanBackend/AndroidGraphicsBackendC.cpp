#include <GPlatform/Renderer/Android/AndroidGraphicsBackendC.h>
#include <GPlatform/Renderer/Android/AndroidGraphicsBackend.hpp>
#include <new>
using GPlatform::Renderer::Android::AndroidGraphicsBackend;
extern "C" {
uint32_t gplatform_android_renderer_abi_version(void) { return 1; }
uint32_t gplatform_android_renderer_shader_runtime_abi_version(void) { return GPLATFORM_ANDROID_SHADER_RUNTIME_ABI_V1; }
GpAndroidRendererHandle gplatform_android_renderer_create(void) {
    return static_cast<GpAndroidRendererHandle>(new (std::nothrow) AndroidGraphicsBackend());
}
void gplatform_android_renderer_destroy(GpAndroidRendererHandle handle) {
    delete static_cast<AndroidGraphicsBackend*>(handle);
}
int32_t gplatform_android_renderer_attach_window(GpAndroidRendererHandle handle, ANativeWindow* window, int32_t preferVulkan) {
    auto* backend = static_cast<AndroidGraphicsBackend*>(handle);
    return backend && backend->Initialize(window, preferVulkan != 0) ? 1 : 0;
}
void gplatform_android_renderer_detach_window(GpAndroidRendererHandle handle) {
    if (auto* backend = static_cast<AndroidGraphicsBackend*>(handle)) backend->Shutdown();
}
int32_t gplatform_android_renderer_create_gles_program(GpAndroidRendererHandle handle,
    const char* vertex_source, uint32_t vertex_bytes, const char* fragment_source, uint32_t fragment_bytes,
    const char* expected_vertex_sha256, const char* expected_fragment_sha256, uint64_t* program_handle, char* diagnostic, uint32_t diagnostic_capacity, uint32_t* required_bytes) {
    auto* backend = static_cast<AndroidGraphicsBackend*>(handle);
    return backend && backend->CompileOpenGLESProgram(vertex_source, vertex_bytes, fragment_source,
        fragment_bytes, expected_vertex_sha256, expected_fragment_sha256, program_handle,
        diagnostic, diagnostic_capacity, required_bytes) ? 1 : 0;
}
void gplatform_android_renderer_destroy_gles_program(GpAndroidRendererHandle handle, uint64_t program_handle) {
    if (auto* backend = static_cast<AndroidGraphicsBackend*>(handle)) backend->DestroyOpenGLESProgram(program_handle);
}
int32_t gplatform_android_renderer_create_vulkan_shader_module(GpAndroidRendererHandle handle,
    const void* spirv_bytes, uint32_t byte_count, const char* target_environment, const char* expected_sha256,
    uint64_t* module_handle,
    char* diagnostic, uint32_t diagnostic_capacity, uint32_t* required_bytes) {
    auto* backend = static_cast<AndroidGraphicsBackend*>(handle);
    return backend && backend->CreateVulkanShaderModule(spirv_bytes, byte_count, target_environment, expected_sha256,
        module_handle, diagnostic, diagnostic_capacity, required_bytes) ? 1 : 0;
}
void gplatform_android_renderer_destroy_vulkan_shader_module(GpAndroidRendererHandle handle, uint64_t module_handle) {
    if (auto* backend = static_cast<AndroidGraphicsBackend*>(handle)) backend->DestroyVulkanShaderModule(module_handle);
}
int32_t gplatform_android_renderer_create_vulkan_mesh(GpAndroidRendererHandle handle,
    const void* vertices, uint32_t vertex_bytes, uint32_t vertex_count, uint32_t vertex_stride,
    const void* indices, uint32_t index_bytes, uint32_t index_count, uint32_t index_element_size,
    uint64_t* mesh_handle) {
    auto* backend = static_cast<AndroidGraphicsBackend*>(handle);
    return backend && backend->CreateVulkanMesh(vertices, vertex_bytes, vertex_count, vertex_stride,
        indices, index_bytes, index_count, index_element_size, mesh_handle) ? 1 : 0;
}
int32_t gplatform_android_renderer_record_vulkan_mesh_draw(GpAndroidRendererHandle handle,
    void* command_buffer, uint64_t mesh_handle, uint32_t instance_count) {
    auto* backend = static_cast<AndroidGraphicsBackend*>(handle);
    return backend && backend->RecordVulkanMeshDraw(command_buffer, mesh_handle, instance_count) ? 1 : 0;
}
void gplatform_android_renderer_destroy_vulkan_mesh(GpAndroidRendererHandle handle, uint64_t mesh_handle) {
    if (auto* backend = static_cast<AndroidGraphicsBackend*>(handle)) backend->DestroyVulkanMesh(mesh_handle);
}
int32_t gplatform_android_renderer_present_clear(GpAndroidRendererHandle handle, float r, float g, float b, float a) {
    auto* backend = static_cast<AndroidGraphicsBackend*>(handle);
    return backend && backend->PresentClear(r, g, b, a) ? 1 : 0;
}
int32_t gplatform_android_renderer_resize(GpAndroidRendererHandle handle, ANativeWindow* window) {
    auto* backend = static_cast<AndroidGraphicsBackend*>(handle);
    return backend && backend->Resize(window) ? 1 : 0;
}
uint32_t gplatform_android_renderer_api(GpAndroidRendererHandle handle) {
    auto* backend = static_cast<AndroidGraphicsBackend*>(handle);
    return backend ? static_cast<uint32_t>(backend->Api()) : 0;
}
const char* gplatform_android_renderer_last_error(GpAndroidRendererHandle handle) {
    auto* backend = static_cast<AndroidGraphicsBackend*>(handle);
    return backend ? backend->LastError().c_str() : "invalid renderer handle";
}
int32_t gplatform_android_renderer_configure_validation(
    GpAndroidRendererHandle handle, const GpAndroidVulkanValidationConfigV1* config) {
    auto* backend = static_cast<AndroidGraphicsBackend*>(handle);
    if (!backend || !config ||
        config->struct_size < sizeof(GpAndroidVulkanValidationConfigV1) ||
        config->abi_version != GPLATFORM_ANDROID_VULKAN_VALIDATION_ABI_V1 ||
        config->require_layer > 1 || config->require_requested_features > 1 ||
        config->enable_debug_utils > 1) return 0;
    GPlatform::Renderer::Android::VulkanValidationConfig native{};
    native.mode = config->mode;
    native.requireLayer = config->require_layer != 0;
    native.requireRequestedFeatures = config->require_requested_features != 0;
    native.enableDebugUtils = config->enable_debug_utils != 0;
    return backend->ConfigureValidation(native) ? 1 : 0;
}
int32_t gplatform_android_renderer_get_validation_status(
    GpAndroidRendererHandle handle, GpAndroidVulkanValidationStatusV1* status) {
    auto* backend = static_cast<AndroidGraphicsBackend*>(handle);
    if (!backend || !status || status->struct_size < sizeof(GpAndroidVulkanValidationStatusV1) ||
        status->abi_version != GPLATFORM_ANDROID_VULKAN_VALIDATION_ABI_V1) return 0;
    const auto native = backend->ValidationStatus();
    status->struct_size = sizeof(GpAndroidVulkanValidationStatusV1);
    status->abi_version = GPLATFORM_ANDROID_VULKAN_VALIDATION_ABI_V1;
    status->requested_mode = native.requestedMode;
    status->flags = 0;
    if (native.layerEnumerated) status->flags |= GPLATFORM_ANDROID_VULKAN_VALIDATION_LAYER_ENUMERATED;
    if (native.layerEnabled) status->flags |= GPLATFORM_ANDROID_VULKAN_VALIDATION_LAYER_ENABLED;
    if (native.debugUtilsEnabled) status->flags |= GPLATFORM_ANDROID_VULKAN_DEBUG_UTILS_ENABLED;
    if (native.validationFeaturesEnabled) status->flags |= GPLATFORM_ANDROID_VULKAN_FEATURES_CONFIGURED;
    if (native.gpuAssistedConfigured) status->flags |= GPLATFORM_ANDROID_VULKAN_GPU_ASSISTED_CONFIGURED;
    status->error_count = native.errorCount;
    status->warning_count = native.warningCount;
    status->dropped_message_count = native.droppedMessageCount;
    return 1;
}
int32_t gplatform_android_renderer_pop_validation_message(
    GpAndroidRendererHandle handle, char* destination, uint32_t capacity, uint32_t* required_bytes) {
    auto* backend = static_cast<AndroidGraphicsBackend*>(handle);
    return backend && backend->TryPopValidationMessage(destination, capacity, required_bytes) ? 1 : 0;
}
}
