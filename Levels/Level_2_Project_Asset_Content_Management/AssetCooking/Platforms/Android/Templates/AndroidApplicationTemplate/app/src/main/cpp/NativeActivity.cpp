#include <android/log.h>
#include <android_native_app_glue.h>

namespace {
constexpr const char* kLogTag = "GPlatformAndroid";

void handle_command(android_app* app, int32_t command) {
    switch (command) {
    case APP_CMD_INIT_WINDOW:
        __android_log_print(ANDROID_LOG_INFO, kLogTag,
                            "Native window created; renderer attachment is pending runtime integration.");
        break;
    case APP_CMD_TERM_WINDOW:
        __android_log_print(ANDROID_LOG_INFO, kLogTag,
                            "Native window destroyed; presentation must stop.");
        break;
    case APP_CMD_GAINED_FOCUS:
        __android_log_print(ANDROID_LOG_INFO, kLogTag, "Application gained focus.");
        break;
    case APP_CMD_LOST_FOCUS:
        __android_log_print(ANDROID_LOG_INFO, kLogTag, "Application lost focus.");
        break;
    default:
        break;
    }
    (void)app;
}
} // namespace

void android_main(android_app* app) {
    app_dummy();
    app->onAppCmd = handle_command;

    while (app->destroyRequested == 0) {
        int events = 0;
        android_poll_source* source = nullptr;
        const int timeout_ms = app->window != nullptr ? 16 : -1;
        const int ident = ALooper_pollOnce(timeout_ms, nullptr, &events,
                                           reinterpret_cast<void**>(&source));
        if (ident >= 0 && source != nullptr) {
            source->process(app, source);
        }
    }
}
