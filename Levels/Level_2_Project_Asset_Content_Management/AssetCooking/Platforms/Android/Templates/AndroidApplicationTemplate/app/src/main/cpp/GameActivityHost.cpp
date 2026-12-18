#include <game-activity/native_app_glue/android_native_app_glue.h>

#include <android/log.h>
#include <cstdint>

namespace {
constexpr char kLogTag[] = "GPlatformAndroidHost";

struct HostLifecycle final {
    bool started{false};
    bool resumed{false};
    bool focused{false};
    bool surfaceAvailable{false};
};

void on_app_command(android_app* app, std::int32_t command) {
    auto* state = static_cast<HostLifecycle*>(app->userData);
    if (state == nullptr) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag,
                            "Lifecycle callback received without host state.");
        return;
    }

    switch (command) {
    case APP_CMD_START:
        state->started = true;
        break;
    case APP_CMD_RESUME:
        state->started = true;
        state->resumed = true;
        break;
    case APP_CMD_PAUSE:
        state->resumed = false;
        break;
    case APP_CMD_STOP:
        state->resumed = false;
        state->started = false;
        state->focused = false;
        break;
    case APP_CMD_GAINED_FOCUS:
        state->focused = true;
        break;
    case APP_CMD_LOST_FOCUS:
        state->focused = false;
        break;
    case APP_CMD_INIT_WINDOW:
        state->surfaceAvailable = app->window != nullptr;
        break;
    case APP_CMD_TERM_WINDOW:
        state->surfaceAvailable = false;
        break;
    default:
        break;
    }
}
} // namespace

extern "C" void android_main(android_app* app) {
    if (app == nullptr) {
        return;
    }

    app_dummy();
    HostLifecycle lifecycle{};
    app->userData = &lifecycle;
    app->onAppCmd = on_app_command;

    __android_log_print(ANDROID_LOG_INFO, kLogTag,
                        "GameActivity native host initialized; engine session and renderer composition are not connected yet.");

    // This first integration stage is deliberately event-driven. It does not
    // spin a placeholder frame loop while the engine session/renderer is absent.
    while (app->destroyRequested == 0) {
        int events = 0;
        android_poll_source* source = nullptr;
        const int identifier = ALooper_pollOnce(
            -1, nullptr, &events, reinterpret_cast<void**>(&source));
        if (identifier >= 0 && source != nullptr) {
            source->process(app, source);
        }
    }

    app->onAppCmd = nullptr;
    app->userData = nullptr;
}
