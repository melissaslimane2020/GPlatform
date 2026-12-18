#include <game-activity/native_app_glue/android_native_app_glue.h>
#include <GPlatform/Android/AndroidAssetProvider.h>
#include <GPlatform/Runtime/Android/AndroidGameSessionApi.h>
#include <GPlatform/Runtime/Android/AndroidHostCoordinator.hpp>
#include <android/choreographer.h>
#include <android/configuration.h>
#include <android/input.h>
#include <android/log.h>
#include <android/native_window.h>
#include <dlfcn.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace {
using namespace GPlatform::Runtime::Android;
constexpr char kTag[] = "GPlatformAndroidHost";
constexpr char kRuntime[] = "libgplatform_runtime.so";
constexpr char kRenderer[] = "libgplatform_renderer.so";
constexpr char kAudio[] = "libgplatform_audio.so";
constexpr char kManifest[] = "gplatform/gplatform-runtime-manifest.json";

using Version = std::uint32_t (*)();
using Create = void* (*)();
using Destroy = void (*)(void*);
using Action = std::int32_t (*)(void*);
using Attach = std::int32_t (*)(void*, ANativeWindow*, std::int32_t);
using Detach = void (*)(void*);
using Resize = std::int32_t (*)(void*, ANativeWindow*);
using Present = std::int32_t (*)(void*, float, float, float, float);
using Focus = std::int32_t (*)(void*, std::int32_t);

template<class T> T get(void* library, const char* name) noexcept {
    return library ? reinterpret_cast<T>(dlsym(library, name)) : nullptr;
}

class Session final : public IAndroidGameSession {
public:
    Session(const GpAndroidRuntimeApiV1* api, void* runtime) : api_(api), runtime_(runtime) {}
    bool Start() noexcept override { return api_ && runtime_ && api_->start(runtime_) != 0; }
    void Pause() noexcept override { if (api_ && runtime_) api_->pause(runtime_); }
    void Resume() noexcept override { if (api_ && runtime_) api_->resume(runtime_); }
    void Stop() noexcept override { if (api_ && runtime_) api_->stop(runtime_); }
    bool AdvanceFrame(double dt) noexcept override {
        return api_ && runtime_ && std::isfinite(dt) && dt > 0.0 &&
               api_->advance_frame(runtime_, dt) != 0;
    }
private:
    const GpAndroidRuntimeApiV1* api_{};
    void* runtime_{};
};

class Renderer final : public IAndroidRendererHost {
public:
    Renderer(void* p, Attach a, Detach d, Resize z, Present f)
        : p_(p), attach_(a), detach_(d), resize_(z), present_(f) {}
    bool AttachWindow(void* w, std::uint64_t) noexcept override {
        return p_ && w && attach_ && attach_(p_, static_cast<ANativeWindow*>(w), 1) != 0;
    }
    void DetachWindow(std::uint64_t) noexcept override { if (p_ && detach_) detach_(p_); }
    bool ResizeWindow(void* w) noexcept override {
        return p_ && w && resize_ && resize_(p_, static_cast<ANativeWindow*>(w)) != 0;
    }
    bool RenderFrame() noexcept override {
        return p_ && present_ && present_(p_, 0.025f, 0.035f, 0.055f, 1.0f) != 0;
    }
private:
    void* p_{}; Attach attach_{}; Detach detach_{}; Resize resize_{}; Present present_{};
};

class Audio final : public IAndroidAudioHost {
public:
    Audio(void* p, Action s, Action pause, Action resume, Action stop, Focus focus)
        : p_(p), start_(s), pause_(pause), resume_(resume), stop_(stop), focus_(focus) {}
    bool Start() noexcept override { return p_ && start_ && start_(p_) != 0; }
    void Pause() noexcept override { if (p_ && pause_) (void)pause_(p_); }
    void Resume() noexcept override { if (p_ && resume_) (void)resume_(p_); }
    void Stop() noexcept override { if (p_ && stop_) (void)stop_(p_); }
    void SetFocused(bool v) noexcept override { if (p_ && focus_) (void)focus_(p_, v ? 1 : 0); }
private:
    void* p_{}; Action start_{}; Action pause_{}; Action resume_{}; Action stop_{}; Focus focus_{};
};

struct State {
    android_app* app{};
    AChoreographer* choreographer{};
    AndroidHostCoordinator* host{};
    const GpAndroidRuntimeApiV1* runtimeApi{};
    void* runtime{};
    void* runtimeLibrary{};
    void* rendererLibrary{};
    void* renderer{};
    void* audioLibrary{};
    void* audio{};
    Destroy destroyRenderer{};
    Destroy destroyAudio{};
    GpAndroidAssetStore assets{};
    bool framePosted{};
    bool hasFrameTime{};
    bool surfaceFrameLogged{};
    bool readyLogged{};
    bool failureLogged{};
    long lastFrameTime{};
};
void postFrame(State* s);

void publishMetrics(State* s) {
    if (!s || !s->runtimeApi || !s->runtime || !s->app) return;
    GpAndroidDisplayMetricsV1 m{};
    m.struct_size = sizeof(m);
    m.surface_generation = s->host ? s->host->State().surfaceGeneration : 0;
    if (s->app->window) {
        m.pixel_width = ANativeWindow_getWidth(s->app->window);
        m.pixel_height = ANativeWindow_getHeight(s->app->window);
    }
    if (s->app->config) {
        m.density_dpi = AConfiguration_getDensity(s->app->config);
        m.orientation = AConfiguration_getOrientation(s->app->config);
    }
    m.rotation = 0;
    m.refresh_rate_hz = 0.0f;
    s->runtimeApi->on_display_metrics(s->runtime, &m);
}

std::int32_t onInput(android_app* app, AInputEvent* event) {
    auto* s = app ? static_cast<State*>(app->userData) : nullptr;
    if (!s || !event || !s->host || !s->runtimeApi || !s->runtime ||
        !s->host->State().canAcceptGameplayInput()) return 0;
    GpAndroidInputEventV1 out{};
    out.struct_size = sizeof(out);
    out.source = AInputEvent_getSource(event);
    out.device_id = AInputEvent_getDeviceId(event);
    out.event_time_nanos = AInputEvent_getEventTime(event);
    const auto type = AInputEvent_getType(event);
    if (type == AINPUT_EVENT_TYPE_KEY) {
        out.kind = 1;
        out.action = AKeyEvent_getAction(event);
        out.key_code = AKeyEvent_getKeyCode(event);
        out.meta_state = AKeyEvent_getMetaState(event);
        out.repeat_count = AKeyEvent_getRepeatCount(event);
    } else if (type == AINPUT_EVENT_TYPE_MOTION) {
        out.kind = 2;
        out.action = AMotionEvent_getAction(event);
        const auto count = AMotionEvent_getPointerCount(event);
        out.pointer_count = static_cast<std::uint32_t>(
            std::min<std::size_t>(count, GPLATFORM_ANDROID_RUNTIME_MAX_POINTERS));
        for (std::uint32_t i = 0; i < out.pointer_count; ++i) {
            auto& p = out.pointers[i];
            p.id = AMotionEvent_getPointerId(event, i);
            p.x = AMotionEvent_getX(event, i);
            p.y = AMotionEvent_getY(event, i);
            p.pressure = AMotionEvent_getPressure(event, i);
            p.size = AMotionEvent_getSize(event, i);
            p.axis_x = AMotionEvent_getAxisValue(AMOTION_EVENT_AXIS_X, event, i);
            p.axis_y = AMotionEvent_getAxisValue(AMOTION_EVENT_AXIS_Y, event, i);
            p.axis_hat_x = AMotionEvent_getAxisValue(AMOTION_EVENT_AXIS_HAT_X, event, i);
            p.axis_hat_y = AMotionEvent_getAxisValue(AMOTION_EVENT_AXIS_HAT_Y, event, i);
        }
    } else return 0;
    // This payload is stack-owned. The runtime callback must copy or queue it before returning.
    return s->runtimeApi->on_input_event(s->runtime, &out) != 0 ? 1 : 0;
}

void onFrame(long frameTimeNanos, void* context) {
    auto* s = static_cast<State*>(context);
    if (!s) return;
    s->framePosted = false;
    if (!s->app || s->app->destroyRequested || !s->host || !s->host->State().canPresent()) return;
    double dt = 1.0 / 60.0;
    if (s->hasFrameTime && frameTimeNanos > s->lastFrameTime)
        dt = static_cast<double>(frameTimeNanos - s->lastFrameTime) / 1.0e9;
    s->lastFrameTime = frameTimeNanos;
    s->hasFrameTime = true;
    if (!s->host->OnFrame(dt)) {
        if (!s->failureLogged) {
            __android_log_print(ANDROID_LOG_ERROR, kTag, "Runtime frame advancement/presentation failed; scheduling stopped.");
            s->failureLogged = true;
        }
        return;
    }
    s->failureLogged = false;
    if (!s->surfaceFrameLogged) {
        __android_log_print(ANDROID_LOG_INFO, kTag,
            "GPLATFORM_ANDROID_SURFACE_FRAME_PRESENTED generation=%llu",
            static_cast<unsigned long long>(s->host->State().surfaceGeneration));
        s->surfaceFrameLogged = true;
    }
    if (!s->readyLogged && s->runtimeApi && s->runtime &&
        s->runtimeApi->is_ready(s->runtime) != 0) {
        s->readyLogged = true;
        __android_log_print(ANDROID_LOG_INFO, kTag,
            "GPLATFORM_ANDROID_RUNTIME_READY generation=%llu",
            static_cast<unsigned long long>(s->host->State().surfaceGeneration));
    }
    postFrame(s);
}

void postFrame(State* s) {
    if (!s || s->framePosted || !s->host || !s->choreographer ||
        !s->host->State().canPresent() || !s->host->RendererAttached() ||
        !s->host->SessionStarted()) return;
    s->framePosted = true;
    AChoreographer_postFrameCallback(s->choreographer, onFrame, s);
}

void onAppCommand(android_app* app, std::int32_t cmd) {
    auto* s = app ? static_cast<State*>(app->userData) : nullptr;
    if (!s || !s->host) return;
    bool ok = true;
    switch (cmd) {
    case APP_CMD_START: ok = s->host->Apply(LifecycleEvent::Start); break;
    case APP_CMD_RESUME:
        s->hasFrameTime = false; s->failureLogged = false;
        ok = s->host->Apply(LifecycleEvent::Resume);
        if (ok) postFrame(s);
        break;
    case APP_CMD_PAUSE:
        s->hasFrameTime = false; ok = s->host->Apply(LifecycleEvent::Pause); break;
    case APP_CMD_STOP:
        s->hasFrameTime = false; ok = s->host->Apply(LifecycleEvent::Stop); break;
    case APP_CMD_GAINED_FOCUS: ok = s->host->Apply(LifecycleEvent::FocusGained); break;
    case APP_CMD_LOST_FOCUS: ok = s->host->Apply(LifecycleEvent::FocusLost); break;
    case APP_CMD_INIT_WINDOW:
        ok = app->window && s->host->Apply(LifecycleEvent::SurfaceCreated, app->window);
        if (ok) { s->surfaceFrameLogged = false; publishMetrics(s); postFrame(s); }
        break;
    case APP_CMD_TERM_WINDOW:
        ok = s->host->Apply(LifecycleEvent::SurfaceDestroyed); s->hasFrameTime = false; break;
    case APP_CMD_WINDOW_RESIZED:
    case APP_CMD_CONTENT_RECT_CHANGED:
    case APP_CMD_CONFIG_CHANGED:
        if (app->window) { ok = s->host->OnWindowChanged(app->window); if (ok) publishMetrics(s); }
        break;
    case APP_CMD_WINDOW_REDRAW_NEEDED: postFrame(s); break;
    case APP_CMD_DESTROY: ok = s->host->Apply(LifecycleEvent::Destroy); break;
    case APP_CMD_LOW_MEMORY:
        __android_log_print(ANDROID_LOG_WARN, kTag, "Android reported low memory."); break;
    default: break;
    }
    if (!ok) __android_log_print(ANDROID_LOG_ERROR, kTag,
        "Rejected GameActivity app command %d; host state was not advanced.", cmd);
}
} // namespace

extern "C" void android_main(android_app* app) {
    if (!app) return;
    app_dummy();
    State s{};
    s.app = app;
    s.choreographer = AChoreographer_getInstance();
    s.assets = gplatform_android_asset_store_create(app->activity ? app->activity->assetManager : nullptr);
    if (s.assets) {
        auto manifest = gplatform_android_asset_open(s.assets, kManifest);
        if (manifest) gplatform_android_asset_close(manifest);
        else __android_log_print(ANDROID_LOG_ERROR, kTag, "Missing packaged runtime manifest: %s", kManifest);
    }

    s.rendererLibrary = dlopen(kRenderer, RTLD_NOW | RTLD_LOCAL);
    s.audioLibrary = dlopen(kAudio, RTLD_NOW | RTLD_LOCAL);
    s.runtimeLibrary = dlopen(kRuntime, RTLD_NOW | RTLD_LOCAL);

    auto rendererVersion = get<Version>(s.rendererLibrary, "gplatform_android_renderer_abi_version");
    auto createRenderer = get<Create>(s.rendererLibrary, "gplatform_android_renderer_create");
    s.destroyRenderer = get<Destroy>(s.rendererLibrary, "gplatform_android_renderer_destroy");
    auto attach = get<Attach>(s.rendererLibrary, "gplatform_android_renderer_attach_window");
    auto detach = get<Detach>(s.rendererLibrary, "gplatform_android_renderer_detach_window");
    auto resize = get<Resize>(s.rendererLibrary, "gplatform_android_renderer_resize");
    auto present = get<Present>(s.rendererLibrary, "gplatform_android_renderer_present_clear");
    if (rendererVersion && rendererVersion() == 1 && createRenderer && s.destroyRenderer &&
        attach && detach && resize && present) s.renderer = createRenderer();

    auto audioVersion = get<Version>(s.audioLibrary, "gplatform_android_audio_abi_version");
    auto createAudio = get<Create>(s.audioLibrary, "gplatform_android_audio_create");
    s.destroyAudio = get<Destroy>(s.audioLibrary, "gplatform_android_audio_destroy");
    auto audioStart = get<Action>(s.audioLibrary, "gplatform_android_audio_start");
    auto audioPause = get<Action>(s.audioLibrary, "gplatform_android_audio_pause");
    auto audioResume = get<Action>(s.audioLibrary, "gplatform_android_audio_resume");
    auto audioStop = get<Action>(s.audioLibrary, "gplatform_android_audio_stop");
    auto audioFocus = get<Focus>(s.audioLibrary, "gplatform_android_audio_set_focus");
    if (audioVersion && audioVersion() == 1 && createAudio && s.destroyAudio &&
        audioStart && audioPause && audioResume && audioStop && audioFocus) s.audio = createAudio();

    auto getApi = get<GpAndroidRuntimeGetApiFn>(s.runtimeLibrary, "gplatform_android_runtime_get_api");
    if (getApi) {
        const auto* api = getApi(GPLATFORM_ANDROID_RUNTIME_ABI_V1);
        if (api && api->abi_version == GPLATFORM_ANDROID_RUNTIME_ABI_V1 &&
            api->struct_size >= sizeof(GpAndroidRuntimeApiV1) && api->create && api->destroy &&
            api->start && api->pause && api->resume && api->stop && api->advance_frame &&
            api->is_ready && api->on_input_event && api->on_display_metrics) {
            GpAndroidRuntimeHostV1 hostInfo{};
            hostInfo.struct_size = sizeof(hostInfo);
            hostInfo.abi_version = GPLATFORM_ANDROID_RUNTIME_ABI_V1;
            hostInfo.android_app = app;
            hostInfo.asset_manager = app->activity ? app->activity->assetManager : nullptr;
            hostInfo.runtime_manifest_asset_path = kManifest;
            void* runtime = nullptr;
            if (api->create(&hostInfo, &runtime) != 0 && runtime) {
                s.runtimeApi = api;
                s.runtime = runtime;
            }
        }
    }

    Renderer renderer(s.renderer, attach, detach, resize, present);
    Audio audio(s.audio, audioStart, audioPause, audioResume, audioStop, audioFocus);
    Session session(s.runtimeApi, s.runtime);
    AndroidHostCoordinator coordinator(session, renderer, audio);
    s.host = &coordinator;
    app->userData = &s;
    app->onAppCmd = onAppCommand;
    app->onInputEvent = onInput;
    android_app_set_key_event_filter(app, nullptr);
    android_app_set_motion_event_filter(app, nullptr);

    if (!s.runtime) __android_log_print(ANDROID_LOG_ERROR, kTag,
        "Level 6 runtime %s is missing, incompatible, or failed to initialize.", kRuntime);
    if (!s.renderer) __android_log_print(ANDROID_LOG_ERROR, kTag, "Level 5 renderer ABI is unavailable.");
    if (!s.audio) __android_log_print(ANDROID_LOG_WARN, kTag, "Level 7 audio ABI is unavailable.");
    if (!s.choreographer) __android_log_print(ANDROID_LOG_ERROR, kTag, "AChoreographer is unavailable.");

    while (app->destroyRequested == 0) {
        int events = 0;
        android_poll_source* source = nullptr;
        const int result = ALooper_pollOnce(-1, nullptr, &events, reinterpret_cast<void**>(&source));
        if (result >= 0 && source) source->process(app, source);
    }
    if (!coordinator.State().destroyed) (void)coordinator.Apply(LifecycleEvent::Destroy);
    app->onInputEvent = nullptr;
    app->onAppCmd = nullptr;
    app->userData = nullptr;
    if (s.runtime && s.runtimeApi) s.runtimeApi->destroy(s.runtime);
    if (s.renderer && s.destroyRenderer) s.destroyRenderer(s.renderer);
    if (s.audio && s.destroyAudio) s.destroyAudio(s.audio);
    if (s.assets) gplatform_android_asset_store_destroy(s.assets);
    if (s.runtimeLibrary) dlclose(s.runtimeLibrary);
    if (s.rendererLibrary) dlclose(s.rendererLibrary);
    if (s.audioLibrary) dlclose(s.audioLibrary);
}
