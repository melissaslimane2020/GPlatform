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
uint32_t gplatform_android_renderer_abi_version(void);
GpAndroidRendererHandle gplatform_android_renderer_create(void);
void gplatform_android_renderer_destroy(GpAndroidRendererHandle handle);
int32_t gplatform_android_renderer_attach_window(GpAndroidRendererHandle handle, ANativeWindow* window, int32_t prefer_vulkan);
void gplatform_android_renderer_detach_window(GpAndroidRendererHandle handle);
int32_t gplatform_android_renderer_present_clear(GpAndroidRendererHandle handle, float red, float green, float blue, float alpha);
int32_t gplatform_android_renderer_resize(GpAndroidRendererHandle handle, ANativeWindow* window);
uint32_t gplatform_android_renderer_api(GpAndroidRendererHandle handle);
const char* gplatform_android_renderer_last_error(GpAndroidRendererHandle handle);
#ifdef __cplusplus
}
#endif
