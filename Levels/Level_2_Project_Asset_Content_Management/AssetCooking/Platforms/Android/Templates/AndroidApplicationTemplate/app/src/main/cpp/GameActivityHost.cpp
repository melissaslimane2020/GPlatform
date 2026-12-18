#include <game-activity/native_app_glue/android_native_app_glue.h>

#include "GPlatformAndroidDiagnostics.hpp"

#include <cstdint>

namespace {
using GPlatform::Android::Diagnostics::Severity;
using GPlatform::Android::Diagnostics::Subsystem;
using GPlatform::Android::Diagnostics::Write;

struct HostLifecycle final {
    bool started{false};
    bool resumed{false};
    bool focused{false};
    bool surfaceAvailable{false};
};

void on_app_command(android_app* app, std::int32_t command) {
    auto* state = static_cast<HostLifecycle*>(app->userData);
    if (state == nullptr) {
        Write(Severity::Error, Subsystem::AndroidHost, "lifecycle_callback_without_state");
        return;
    }

    const auto previousStarted = state->started;
    const auto previousResumed = state->resumed;
    const auto previousFocused = state->focused;
    const auto previousSurface = state->surfaceAvailable;
    const char* event = "unhandled_app_command";

    switch (command) {
    case APP_CMD_START:
        state->started = true;
        event = "activity_started";
        break;
    case APP_CMD_RESUME:
        state->started = true;
        state->resumed = true;
        event = "activity_resumed";
        break;
    case APP_CMD_PAUSE:
        state->resumed = false;
        event = "activity_paused";
        break;
    case APP_CMD_STOP:
        state->resumed = false;
        state->started = false;
        state->focused = false;
        event = "activity_stopped";
        break;
    case APP_CMD_GAINED_FOCUS:
        state->focused = true;
        event = "window_focus_gained";
        break;
    case APP_CMD_LOST_FOCUS:
        state->focused = false;
        event = "window_focus_lost";
        break;
    case APP_CMD_INIT_WINDOW:
        state->surfaceAvailable = app->window != nullptr;
        event = "native_surface_created";
        break;
    case APP_CMD_TERM_WINDOW:
        state->surfaceAvailable = false;
        event = "native_surface_destroyed";
        break;
    default:
        break;
    }

    if (previousStarted != state->started || previousResumed != state->resumed ||
        previousFocused != state->focused || previousSurface != state->surfaceAvailable) {
        Write(Severity::Info, Subsystem::AndroidHost, event,
              state->surfaceAvailable ? "started/resumed/focused state updated; surface=available"
                                      : "started/resumed/focused state updated; surface=unavailable");
    }
}
} // namespace

extern "C" void android_main(android_app* app) {
    if (app == nullptr) {
        Write(Severity::Fatal, Subsystem::AndroidHost, "android_main_null_app");
        return;
    }

    app_dummy();
    HostLifecycle lifecycle{};
    app->userData = &lifecycle;
    app->onAppCmd = on_app_command;

    Write(Severity::Info, Subsystem::AndroidHost, "game_activity_native_host_initialized",
          "engine session, renderer, asset provider and audio composition are not connected");

    while (app->destroyRequested == 0) {
        int events = 0;
        android_poll_source* source = nullptr;
        const int identifier = ALooper_pollOnce(
            -1, nullptr, &events, reinterpret_cast<void**>(&source));
        if (identifier >= 0 && source != nullptr) {
            source->process(app, source);
        }
    }

    Write(Severity::Info, Subsystem::AndroidHost, "game_activity_native_host_destroyed");
    app->onAppCmd = nullptr;
    app->userData = nullptr;
}
