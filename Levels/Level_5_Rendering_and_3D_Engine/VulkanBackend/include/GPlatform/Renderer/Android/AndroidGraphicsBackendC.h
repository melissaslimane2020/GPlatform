#pragma once
#include <stdint.h>
#ifdef __ANDROID__
#include <android/native_window.h>
#else
struct ANativeWindow;
#endif
#ifdef __cplusplus
extern "C" {
#endif
typedef void* GpAndroidRendererHandle;
#define GPLATFORM_ANDROID_VULKAN_VALIDATION_ABI_V1 1u
#define GPLATFORM_ANDROID_SHADER_RUNTIME_ABI_V1 1u
#define GPLATFORM_ANDROID_VULKAN_VALIDATION_LAYER_ENUMERATED (1u << 0)
#define GPLATFORM_ANDROID_VULKAN_VALIDATION_LAYER_ENABLED (1u << 1)
#define GPLATFORM_ANDROID_VULKAN_DEBUG_UTILS_ENABLED (1u << 2)
#define GPLATFORM_ANDROID_VULKAN_FEATURES_CONFIGURED (1u << 3)
#define GPLATFORM_ANDROID_VULKAN_GPU_ASSISTED_CONFIGURED (1u << 4)
typedef struct GpAndroidVulkanValidationConfigV1 {
    uint32_t struct_size;
    uint32_t abi_version;
    uint32_t mode; /* bit 0 core, bit 1 best practices, bit 2 synchronization, bit 3 GPU-assisted */
    uint32_t require_layer;
    uint32_t require_requested_features;
    uint32_t enable_debug_utils;
} GpAndroidVulkanValidationConfigV1;
typedef struct GpAndroidVulkanValidationStatusV1 {
    uint32_t struct_size;
    uint32_t abi_version;
    uint32_t requested_mode;
    uint32_t flags;
    uint64_t error_count;
    uint64_t warning_count;
    uint64_t dropped_message_count;
} GpAndroidVulkanValidationStatusV1;
uint32_t gplatform_android_renderer_abi_version(void);
uint32_t gplatform_android_renderer_shader_runtime_abi_version(void);
GpAndroidRendererHandle gplatform_android_renderer_create(void);
void gplatform_android_renderer_destroy(GpAndroidRendererHandle handle);
int32_t gplatform_android_renderer_attach_window(GpAndroidRendererHandle handle, ANativeWindow* window, int32_t prefer_vulkan);
void gplatform_android_renderer_detach_window(GpAndroidRendererHandle handle);
/* program_handle is an opaque 64-bit engine token, never a raw GLuint. */
int32_t gplatform_android_renderer_create_gles_program(GpAndroidRendererHandle handle,
    const char* vertex_source, uint32_t vertex_bytes, const char* fragment_source, uint32_t fragment_bytes,
    const char* expected_vertex_sha256, const char* expected_fragment_sha256, uint64_t* program_handle, char* diagnostic, uint32_t diagnostic_capacity, uint32_t* required_bytes);
void gplatform_android_renderer_destroy_gles_program(GpAndroidRendererHandle handle, uint64_t program_handle);
/* module_handle is an opaque 64-bit engine token, never a raw VkShaderModule. */
int32_t gplatform_android_renderer_create_vulkan_shader_module(GpAndroidRendererHandle handle,
    const void* spirv_bytes, uint32_t byte_count, const char* target_environment, const char* expected_sha256,
    uint64_t* module_handle,
    char* diagnostic, uint32_t diagnostic_capacity, uint32_t* required_bytes);
void gplatform_android_renderer_destroy_vulkan_shader_module(GpAndroidRendererHandle handle, uint64_t module_handle);
/* Mesh handles are opaque backend tokens. index_element_size is 2 (uint16) or 4 (uint32). */
int32_t gplatform_android_renderer_create_vulkan_mesh(GpAndroidRendererHandle handle,
    const void* vertices, uint32_t vertex_bytes, uint32_t vertex_count, uint32_t vertex_stride,
    const void* indices, uint32_t index_bytes, uint32_t index_count, uint32_t index_element_size,
    uint64_t* mesh_handle);
/* command_buffer must be a recording VkCommandBuffer with a compatible graphics pipeline bound. */
int32_t gplatform_android_renderer_record_vulkan_mesh_draw(GpAndroidRendererHandle handle,
    void* command_buffer, uint64_t mesh_handle, uint32_t instance_count);
void gplatform_android_renderer_destroy_vulkan_mesh(GpAndroidRendererHandle handle, uint64_t mesh_handle);
int32_t gplatform_android_renderer_present_clear(GpAndroidRendererHandle handle, float red, float green, float blue, float alpha);
int32_t gplatform_android_renderer_resize(GpAndroidRendererHandle handle, ANativeWindow* window);
uint32_t gplatform_android_renderer_api(GpAndroidRendererHandle handle);
const char* gplatform_android_renderer_last_error(GpAndroidRendererHandle handle);
int32_t gplatform_android_renderer_configure_validation(
    GpAndroidRendererHandle handle, const GpAndroidVulkanValidationConfigV1* config);
int32_t gplatform_android_renderer_get_validation_status(
    GpAndroidRendererHandle handle, GpAndroidVulkanValidationStatusV1* status);
int32_t gplatform_android_renderer_pop_validation_message(
    GpAndroidRendererHandle handle, char* destination, uint32_t capacity, uint32_t* required_bytes);
#ifdef __cplusplus
}
#endif
