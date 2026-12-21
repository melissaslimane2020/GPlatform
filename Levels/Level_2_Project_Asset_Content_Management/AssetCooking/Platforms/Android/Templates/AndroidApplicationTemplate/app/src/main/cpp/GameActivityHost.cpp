#include <game-activity/native_app_glue/android_native_app_glue.h>
#include <GPlatform/Configuration/ConfigurationAndroidSecretProtector.hpp>
#include <GPlatform/Android/AndroidAssetProvider.h>
#include <GPlatform/Runtime/Android/AndroidGameSessionApi.h>
#include <GPlatform/Runtime/Android/AndroidAdsJniBridge.hpp>
#include <GPlatform/Runtime/Android/AndroidHostCoordinator.hpp>
#include "GPlatformAndroidDiagnostics.hpp"
#include <game-activity/GameActivity.h>
#include <android/choreographer.h>
#include <android/configuration.h>
#include <android/input.h>
#include <android/log.h>
#include <android/native_window.h>
#if defined(GPLATFORM_GPU_PROFILING)
#include <android/trace.h>
#endif
#include <dlfcn.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <pthread.h>

namespace {
using namespace GPlatform::Runtime::Android;
constexpr char kTag[] = "GPlatformAndroidHost";
constexpr char kRuntime[] = "libgplatform_runtime.so";
constexpr char kRenderer[] = "libgplatform_renderer.so";
constexpr char kAudio[] = "libgplatform_audio.so";
constexpr char kManifest[] = "gplatform-runtime-manifest.json";
constexpr char kPackagedManifest[] = "gplatform/gplatform-runtime-manifest.json";
const GpAndroidAssetApiV1 kAssetApi{sizeof(GpAndroidAssetApiV1), GPLATFORM_ANDROID_ASSET_API_V1,
    gplatform_android_asset_open, gplatform_android_asset_size,
    gplatform_android_asset_read, gplatform_android_asset_seek, gplatform_android_asset_close};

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

#if defined(GPLATFORM_GPU_PROFILING)
class ScopedTraceSection final {
public:
    explicit ScopedTraceSection(const char* name) noexcept { ATrace_beginSection(name); }
    ~ScopedTraceSection() { ATrace_endSection(); }
    ScopedTraceSection(const ScopedTraceSection&) = delete;
    ScopedTraceSection& operator=(const ScopedTraceSection&) = delete;
};

class ScopedAsyncTraceSection final {
public:
    ScopedAsyncTraceSection(const char* name, std::int32_t cookie) noexcept
        : name_(name), cookie_(cookie) { ATrace_beginAsyncSection(name_, cookie_); }
    ~ScopedAsyncTraceSection() { ATrace_endAsyncSection(name_, cookie_); }
    ScopedAsyncTraceSection(const ScopedAsyncTraceSection&) = delete;
    ScopedAsyncTraceSection& operator=(const ScopedAsyncTraceSection&) = delete;
private:
    const char* name_;
    std::int32_t cookie_;
};
#else
class ScopedTraceSection final {
public:
    explicit ScopedTraceSection(const char* name) noexcept { (void)name; }
};
class ScopedAsyncTraceSection final {
public:
    ScopedAsyncTraceSection(const char* name, std::int32_t cookie) noexcept {
        (void)name; (void)cookie;
    }
};
#endif

class Session final : public IAndroidGameSession {
public:
    Session(const GpAndroidRuntimeApiV1* api, void* runtime) : api_(api), runtime_(runtime) {}
    bool Start() noexcept override { return api_ && runtime_ && api_->start(runtime_) != 0; }
    void Pause() noexcept override { if (api_ && runtime_) api_->pause(runtime_); }
    void Resume() noexcept override { if (api_ && runtime_) api_->resume(runtime_); }
    void Stop() noexcept override { if (api_ && runtime_) api_->stop(runtime_); }
    bool AdvanceFrame(double dt) noexcept override {
        ScopedTraceSection trace("GPlatform.Runtime.AdvanceFrame");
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
        ScopedTraceSection trace("GPlatform.Renderer.Present");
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
    AndroidAdsJniBridge adsBridge;
    bool manifestAvailable{};
    bool framePosted{};
    bool hasFrameTime{};
    bool surfaceFrameLogged{};
    bool readyLogged{};
    bool failureLogged{};
    long lastFrameTime{};
};
void postFrame(State* s);

void drainAdsEvents(State* s) {
    if (!s || !s->runtimeApi || !s->runtime ||
        s->runtimeApi->struct_size <
            offsetof(GpAndroidRuntimeApiV1, on_ad_event) + sizeof(s->runtimeApi->on_ad_event) ||
        !s->runtimeApi->on_ad_event) return;
    const auto* adsApi = s->adsBridge.Api();
    if (!adsApi || !adsApi->poll_event) return;
    GpAndroidAdEventV1 event{};
    event.struct_size = sizeof(event);
    for (std::uint32_t drained = 0; drained < 32; ++drained) {
        const auto status = adsApi->poll_event(adsApi->user_data, &event);
        if (status <= 0) break;
        s->runtimeApi->on_ad_event(s->runtime, &event);
    }
}


bool initializeConfigurationSecretBridge(android_app* app) noexcept {
    if (!app || !app->activity || !app->activity->vm || !app->activity->clazz) return false;
    JavaVM* vm = app->activity->vm;
    JNIEnv* env = nullptr;
    bool attached = false;
    const jint status = vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return false;
        attached = true;
    } else if (status != JNI_OK) {
        return false;
    }
    const bool initialized =
        GPlatform::Configuration::Platform::InitializeAndroidSecretProtector(env, app->activity->clazz);
    if (attached) vm->DetachCurrentThread();
    return initialized;
}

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

struct PendingInput { std::int64_t time{}; bool key{}; std::uint64_t index{}; };

std::int64_t uptimeMillisToNanos(std::int64_t value) noexcept {
    if (value <= 0) return 0;
    constexpr std::int64_t scale = 1000000;
    return value > std::numeric_limits<std::int64_t>::max() / scale
        ? std::numeric_limits<std::int64_t>::max() : value * scale;
}

void dispatchKey(State* s, const GameActivityKeyEvent& key) {
    if (!s || !s->host || !s->runtimeApi || !s->runtime ||
        !s->host->State().canAcceptGameplayInput()) return;
    GpAndroidInputEventV1 out{};
    out.struct_size = sizeof(out); out.kind = 1; out.action = key.action;
    out.source = key.source; out.device_id = key.deviceId; out.key_code = key.keyCode;
    out.meta_state = key.metaState; out.repeat_count = key.repeatCount;
    out.flags = key.flags; out.modifiers = key.modifiers;
    out.down_time_nanos = uptimeMillisToNanos(key.downTime); out.event_time_nanos = uptimeMillisToNanos(key.eventTime);
    (void)s->runtimeApi->on_input_event(s->runtime, &out);
}

void dispatchMotion(State* s, const GameActivityMotionEvent& motion) {
    if (!s || !s->host || !s->runtimeApi || !s->runtime ||
        !s->host->State().canAcceptGameplayInput()) return;
    GpAndroidInputEventV1 out{};
    out.struct_size = sizeof(out); out.kind = 2; out.action = motion.action;
    out.source = motion.source; out.device_id = motion.deviceId;
    out.meta_state = motion.metaState; out.event_time_nanos = uptimeMillisToNanos(motion.eventTime);
    out.down_time_nanos = uptimeMillisToNanos(motion.downTime); out.flags = motion.flags; out.edge_flags = motion.edgeFlags;
    out.button_state = motion.buttonState; out.action_button = motion.actionButton;
    out.classification = motion.classification;
    out.precision_x = motion.precisionX; out.precision_y = motion.precisionY;
    out.pointer_count = std::min<std::uint32_t>(motion.pointerCount,
        GPLATFORM_ANDROID_RUNTIME_MAX_POINTERS);
    for (std::uint32_t i = 0; i < out.pointer_count; ++i) {
        auto& dst = out.pointers[i];
        auto& src = const_cast<GameActivityPointerAxes&>(motion.pointers[i]);
        dst.id = src.id;
        dst.x = GameActivityPointerAxes_getX(&src);
        dst.y = GameActivityPointerAxes_getY(&src);
        dst.pressure = GameActivityPointerAxes_getAxisValue(&src, AMOTION_EVENT_AXIS_PRESSURE);
        dst.size = GameActivityPointerAxes_getAxisValue(&src, AMOTION_EVENT_AXIS_SIZE);
        dst.axis_x = GameActivityPointerAxes_getAxisValue(&src, AMOTION_EVENT_AXIS_X);
        dst.axis_y = GameActivityPointerAxes_getAxisValue(&src, AMOTION_EVENT_AXIS_Y);
        dst.axis_hat_x = GameActivityPointerAxes_getAxisValue(&src, AMOTION_EVENT_AXIS_HAT_X);
        dst.axis_hat_y = GameActivityPointerAxes_getAxisValue(&src, AMOTION_EVENT_AXIS_HAT_Y);
        dst.axis_z = GameActivityPointerAxes_getAxisValue(&src, AMOTION_EVENT_AXIS_Z);
        dst.axis_rz = GameActivityPointerAxes_getAxisValue(&src, AMOTION_EVENT_AXIS_RZ);
        dst.axis_vscroll = GameActivityPointerAxes_getAxisValue(&src, AMOTION_EVENT_AXIS_VSCROLL);
        dst.axis_hscroll = GameActivityPointerAxes_getAxisValue(&src, AMOTION_EVENT_AXIS_HSCROLL);
        for (std::uint32_t axis = 0; axis < GPLATFORM_ANDROID_RUNTIME_AXIS_COUNT; ++axis)
            dst.axes[axis] = GameActivityPointerAxes_getAxisValue(&src, static_cast<std::int32_t>(axis));
    }
    (void)s->runtimeApi->on_input_event(s->runtime, &out);
}

void enableInputAxes() {
    for (std::int32_t axis = 0; axis < static_cast<std::int32_t>(GPLATFORM_ANDROID_RUNTIME_AXIS_COUNT); ++axis)
        GameActivityPointerAxes_enableAxis(axis);
}

// GameActivity input is buffered. Swap, dispatch by event timestamp, then clear both queues.
void processInputEvents(State* s) {
    if (!s || !s->app) return;
    ScopedTraceSection trace("GPlatform.InputDispatch");
    android_input_buffer* input = android_app_swap_input_buffers(s->app);
    if (!input) return;
    constexpr std::size_t kCapacity =
        NATIVE_APP_GLUE_MAX_NUM_KEY_EVENTS + NATIVE_APP_GLUE_MAX_NUM_MOTION_EVENTS;
    std::array<PendingInput, kCapacity> pending{};
    std::size_t count = 0;
    const auto keyCount = std::min<std::uint64_t>(
        input->keyEventsCount, NATIVE_APP_GLUE_MAX_NUM_KEY_EVENTS);
    const auto motionCount = std::min<std::uint64_t>(
        input->motionEventsCount, NATIVE_APP_GLUE_MAX_NUM_MOTION_EVENTS);
    for (std::uint64_t i = 0; i < keyCount; ++i)
        pending[count++] = {input->keyEvents[i].eventTime, true, i};
    for (std::uint64_t i = 0; i < motionCount; ++i)
        pending[count++] = {input->motionEvents[i].eventTime, false, i};
    std::stable_sort(pending.begin(), pending.begin() + count,
        [](const PendingInput& x, const PendingInput& y) { return x.time < y.time; });
    for (std::size_t i = 0; i < count; ++i) {
        const auto& item = pending[i];
        if (item.key) dispatchKey(s, input->keyEvents[item.index]);
        else dispatchMotion(s, input->motionEvents[item.index]);
    }
    // Always drain queues, including while paused/unfocused, to prevent stale replay.
    android_app_clear_motion_events(input);
    android_app_clear_key_events(input);
}

void onFrame(long frameTimeNanos, void* context) {
    auto* s = static_cast<State*>(context);
    ScopedTraceSection frameSection("GPlatform.FrameCallback");
    if (!s) return;
    s->framePosted = false;
    if (!s->app || s->app->destroyRequested || !s->host || !s->host->State().canPresent()) return;
    double dt = 1.0 / 60.0;
    if (s->hasFrameTime && frameTimeNanos > s->lastFrameTime)
        dt = static_cast<double>(frameTimeNanos - s->lastFrameTime) / 1.0e9;
    s->lastFrameTime = frameTimeNanos;
    s->hasFrameTime = true;
    processInputEvents(s);
    const auto currentFrame = s->host->FrameIndex();
    const auto nextFrame = currentFrame == std::numeric_limits<std::uint64_t>::max()
        ? currentFrame : currentFrame + 1;
    ScopedAsyncTraceSection frameIdentity("GPlatform.Frame",
        static_cast<std::int32_t>(nextFrame & 0x7fffffffULL));
    drainAdsEvents(s);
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
    ScopedTraceSection lifecycleSection("GPlatform.AndroidHost.Lifecycle");
    if (!s || !s->host) return;
    bool ok = true;
    switch (cmd) {
    case APP_CMD_START:
        GPlatform::Android::Diagnostics::Write(GPlatform::Android::Diagnostics::Severity::Info, GPlatform::Android::Diagnostics::Subsystem::AndroidHost, "activity_started");
        ok = s->host->Apply(LifecycleEvent::Start); break;
    case APP_CMD_RESUME:
        GPlatform::Android::Diagnostics::Write(GPlatform::Android::Diagnostics::Severity::Info, GPlatform::Android::Diagnostics::Subsystem::AndroidHost, "activity_resumed");
        s->hasFrameTime = false; s->failureLogged = false;
        ok = s->host->Apply(LifecycleEvent::Resume);
        if (ok) {
            if (const auto* adsApi = s->adsBridge.Api(); adsApi && adsApi->set_foreground)
                (void)adsApi->set_foreground(adsApi->user_data, 1);
            postFrame(s);
        }
        break;
    case APP_CMD_PAUSE:
        GPlatform::Android::Diagnostics::Write(GPlatform::Android::Diagnostics::Severity::Info, GPlatform::Android::Diagnostics::Subsystem::AndroidHost, "activity_paused");
        s->hasFrameTime = false; ok = s->host->Apply(LifecycleEvent::Pause);
        if (const auto* adsApi = s->adsBridge.Api(); adsApi && adsApi->set_foreground)
            (void)adsApi->set_foreground(adsApi->user_data, 0);
        break;
    case APP_CMD_STOP:
        GPlatform::Android::Diagnostics::Write(GPlatform::Android::Diagnostics::Severity::Info, GPlatform::Android::Diagnostics::Subsystem::AndroidHost, "activity_stopped");
        s->hasFrameTime = false; ok = s->host->Apply(LifecycleEvent::Stop);
        if (const auto* adsApi = s->adsBridge.Api(); adsApi && adsApi->set_foreground)
            (void)adsApi->set_foreground(adsApi->user_data, 0);
        break;
    case APP_CMD_GAINED_FOCUS:
        GPlatform::Android::Diagnostics::Write(GPlatform::Android::Diagnostics::Severity::Info, GPlatform::Android::Diagnostics::Subsystem::AndroidHost, "window_focus_gained");
        ok = s->host->Apply(LifecycleEvent::FocusGained); break;
    case APP_CMD_LOST_FOCUS:
        GPlatform::Android::Diagnostics::Write(GPlatform::Android::Diagnostics::Severity::Info, GPlatform::Android::Diagnostics::Subsystem::AndroidHost, "window_focus_lost");
        ok = s->host->Apply(LifecycleEvent::FocusLost); break;
    case APP_CMD_INIT_WINDOW:
        GPlatform::Android::Diagnostics::Write(GPlatform::Android::Diagnostics::Severity::Info, GPlatform::Android::Diagnostics::Subsystem::AndroidHost, "native_surface_created");
        ok = app->window && s->host->Apply(LifecycleEvent::SurfaceCreated, app->window);
        if (ok) { s->surfaceFrameLogged = false; publishMetrics(s); postFrame(s); }
        break;
    case APP_CMD_TERM_WINDOW:
        GPlatform::Android::Diagnostics::Write(GPlatform::Android::Diagnostics::Severity::Info, GPlatform::Android::Diagnostics::Subsystem::AndroidHost, "native_surface_destroyed");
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
    // Stable name for Android Studio CPU/System Trace thread attribution.
    (void)pthread_setname_np(pthread_self(), "GPlatform.Main");
    State s{};
    s.app = app;
    if (!initializeConfigurationSecretBridge(app)) {
        __android_log_print(ANDROID_LOG_ERROR, kTag,
            "Android Keystore bridge initialization failed; secret configuration operations will fail closed.");
    }
    s.choreographer = AChoreographer_getInstance();
    if (app->activity && app->activity->vm && app->activity->clazz)
        (void)s.adsBridge.Initialize(app->activity->vm, app->activity->clazz);
    s.assets = gplatform_android_asset_store_create(app->activity ? app->activity->assetManager : nullptr);
    if (s.assets) {
        auto manifest = gplatform_android_asset_open(s.assets, kManifest);
        if (manifest) {
            s.manifestAvailable = gplatform_android_asset_size(manifest) > 0;
            gplatform_android_asset_close(manifest);
        }
        if (!s.manifestAvailable) __android_log_print(ANDROID_LOG_ERROR, kTag,
            "Missing or empty packaged runtime manifest: %s", kPackagedManifest);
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
    if (getApi && s.assets && s.manifestAvailable) {
        const auto* api = getApi(GPLATFORM_ANDROID_RUNTIME_ABI_V1);
        if (api && api->abi_version == GPLATFORM_ANDROID_RUNTIME_ABI_V1 &&
            api->struct_size >= offsetof(GpAndroidRuntimeApiV1, on_ad_event) && api->create && api->destroy &&
            api->start && api->pause && api->resume && api->stop && api->advance_frame &&
            api->is_ready && api->on_input_event && api->on_display_metrics) {
            GpAndroidRuntimeHostV1 hostInfo{};
            hostInfo.struct_size = sizeof(hostInfo);
            hostInfo.abi_version = GPLATFORM_ANDROID_RUNTIME_ABI_V1;
            hostInfo.android_app = app;
            hostInfo.asset_manager = app->activity ? app->activity->assetManager : nullptr;
            hostInfo.asset_store = s.assets;
            hostInfo.asset_api = &kAssetApi;
            hostInfo.runtime_manifest_asset_path = kManifest;
            hostInfo.ads_api = s.adsBridge.Api();
            hostInfo.ads_user_data = hostInfo.ads_api ? hostInfo.ads_api->user_data : nullptr;
            void* runtime = nullptr;
            const auto createStatus = api->create(&hostInfo, &runtime);
            if (createStatus != 0 && runtime) {
                s.runtimeApi = api;
                s.runtime = runtime;
            } else if (runtime) {
                api->destroy(runtime);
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
    android_app_set_key_event_filter(app, nullptr);
    android_app_set_motion_event_filter(app, nullptr);
    enableInputAxes();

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
        processInputEvents(&s);
        drainAdsEvents(&s);
    }
    if (!coordinator.State().destroyed) (void)coordinator.Apply(LifecycleEvent::Destroy);
    app->onAppCmd = nullptr;
    app->userData = nullptr;
    if (s.runtime && s.runtimeApi) s.runtimeApi->destroy(s.runtime);
    if (s.renderer && s.destroyRenderer) s.destroyRenderer(s.renderer);
    if (s.audio && s.destroyAudio) s.destroyAudio(s.audio);
    if (const auto* adsApi = s.adsBridge.Api(); adsApi && adsApi->shutdown)
        adsApi->shutdown(adsApi->user_data);
    s.adsBridge.Release();
    if (s.assets) gplatform_android_asset_store_destroy(s.assets);
    if (s.runtimeLibrary) dlclose(s.runtimeLibrary);
    if (s.rendererLibrary) dlclose(s.rendererLibrary);
    if (s.audioLibrary) dlclose(s.audioLibrary);
    GPlatform::Configuration::Platform::ShutdownAndroidSecretProtector();
}
