#include <GPlatform/Renderer/Android/AndroidGraphicsBackendC.h>
#include <GPlatform/Renderer/Android/AndroidGraphicsBackend.hpp>
#include <new>
using GPlatform::Renderer::Android::AndroidGraphicsBackend;
extern "C" {
uint32_t gplatform_android_renderer_abi_version(void) { return 1; }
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
}
