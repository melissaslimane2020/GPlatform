#pragma once

#include <GPlatform/Runtime/Android/AndroidGameSessionApi.h>
#include <jni.h>

#include <cstdio>
#include <cstdlib>
#include <cstddef>
#include <cstring>
#include <string>
#include <limits>

namespace GPlatform::Runtime::Android {

/**
 * Level 6 JNI adapter for the generated Java GMA/UMP bridge.
 * Calls are issued from the GameActivity thread; Java marshals SDK/view work
 * onto Activity.runOnUiThread. SDK callbacks are drained through poll_event.
 */
class AndroidAdsJniBridge final {
public:
    AndroidAdsJniBridge() noexcept {
        api_.struct_size = sizeof(api_);
        api_.abi_version = GPLATFORM_ANDROID_ADS_API_V1;
        api_.user_data = this;
        api_.is_ready = &ReadyThunk;
        api_.load = &LoadThunk;
        api_.show = &ShowThunk;
        api_.destroy = &DestroyThunk;
        api_.set_visible = &VisibleThunk;
        api_.set_foreground = &ForegroundThunk;
        api_.poll_event = &PollThunk;
        api_.shutdown = &ShutdownThunk;
        api_.request_privacy_options = &PrivacyOptionsThunk;
        api_.set_game_screen = &GameScreenThunk;
        api_.privacy_options_available = &PrivacyOptionsAvailableThunk;
    }

    AndroidAdsJniBridge(const AndroidAdsJniBridge&) = delete;
    AndroidAdsJniBridge& operator=(const AndroidAdsJniBridge&) = delete;

    [[nodiscard]] bool Initialize(JavaVM* vm, jobject activity) noexcept {
        if (!vm || !activity || bridgeClass_) return false;
        vm_ = vm;
        JNIEnv* env = nullptr;
        bool attached = false;
        if (!AcquireEnv(&env, &attached)) return false;

        jclass activityClass = env->GetObjectClass(activity);
        jclass classClass = env->FindClass("java/lang/Class");
        jmethodID getName = classClass
            ? env->GetMethodID(classClass, "getName", "()Ljava/lang/String;") : nullptr;
        jstring className = activityClass && getName
            ? static_cast<jstring>(env->CallObjectMethod(activityClass, getName)) : nullptr;
        std::string bridgeName;
        if (className) {
            const char* chars = env->GetStringUTFChars(className, nullptr);
            if (chars) {
                bridgeName.assign(chars);
                env->ReleaseStringUTFChars(className, chars);
                const auto separator = bridgeName.rfind('.');
                if (separator != std::string::npos)
                    bridgeName = bridgeName.substr(0, separator + 1) + "GPlatformAdMobBridge";
                else
                    bridgeName.clear();
            }
        }

        jobject loader = nullptr;
        if (activityClass) {
            jmethodID getLoader = env->GetMethodID(activityClass, "getClassLoader",
                                                    "()Ljava/lang/ClassLoader;");
            if (getLoader) loader = env->CallObjectMethod(activity, getLoader);
        }
        jclass loaderClass = env->FindClass("java/lang/ClassLoader");
        jmethodID loadClass = loaderClass
            ? env->GetMethodID(loaderClass, "loadClass",
                               "(Ljava/lang/String;)Ljava/lang/Class;") : nullptr;
        jstring name = bridgeName.empty() ? nullptr : env->NewStringUTF(bridgeName.c_str());
        jobject localBridge = loader && loadClass && name
            ? env->CallObjectMethod(loader, loadClass, name) : nullptr;

        bool ok = localBridge && !env->ExceptionCheck();
        if (ok) {
            bridgeClass_ = static_cast<jclass>(env->NewGlobalRef(localBridge));
            readyMethod_ = env->GetStaticMethodID(bridgeClass_, "isReady", "()Z");
            loadMethod_ = env->GetStaticMethodID(bridgeClass_, "loadAd", "(Ljava/lang/String;J)V");
            showMethod_ = env->GetStaticMethodID(bridgeClass_, "showAd", "(Ljava/lang/String;J)V");
            destroyMethod_ = env->GetStaticMethodID(bridgeClass_, "destroyAd", "(Ljava/lang/String;)V");
            visibleMethod_ = env->GetStaticMethodID(bridgeClass_, "setAdVisible", "(Ljava/lang/String;Z)V");
            foregroundMethod_ = env->GetStaticMethodID(bridgeClass_, "setRuntimeResumed", "(Z)V");
            pollMethod_ = env->GetStaticMethodID(bridgeClass_, "pollEvent", "()[Ljava/lang/String;");
            shutdownMethod_ = env->GetStaticMethodID(bridgeClass_, "shutdown", "()V");
            privacyOptionsMethod_ = env->GetStaticMethodID(bridgeClass_, "requestPrivacyOptionsForm", "()Z");
            privacyOptionsAvailableMethod_ = env->GetStaticMethodID(
                bridgeClass_, "isPrivacyOptionsRequired", "()Z");
            if (env->ExceptionCheck()) {
                env->ExceptionClear();
                privacyOptionsAvailableMethod_ = nullptr;
            }
            gameScreenMethod_ = env->GetStaticMethodID(bridgeClass_, "setCurrentGameScreen", "(Ljava/lang/String;)V");
            if (env->ExceptionCheck()) { env->ExceptionClear(); gameScreenMethod_ = nullptr; }
            ok = bridgeClass_ && readyMethod_ && loadMethod_ && showMethod_ && destroyMethod_ &&
                 visibleMethod_ && foregroundMethod_ && pollMethod_ && shutdownMethod_ &&
                 privacyOptionsMethod_ && !env->ExceptionCheck();
        }
        if (ok) {
            activity_ = env->NewGlobalRef(activity);
        } else {
            // A missing bridge is expected for exports without AdMob; clear it silently.
            if (env->ExceptionCheck()) env->ExceptionClear();
            if (bridgeClass_) env->DeleteGlobalRef(bridgeClass_);
            bridgeClass_ = nullptr;
        }
        if (name) env->DeleteLocalRef(name);
        if (localBridge) env->DeleteLocalRef(localBridge);
        if (loader) env->DeleteLocalRef(loader);
        if (loaderClass) env->DeleteLocalRef(loaderClass);
        if (className) env->DeleteLocalRef(className);
        if (classClass) env->DeleteLocalRef(classClass);
        if (activityClass) env->DeleteLocalRef(activityClass);
        ReleaseEnv(attached);
        return ok;
    }

    [[nodiscard]] const GpAndroidAdsApiV1* Api() const noexcept {
        return bridgeClass_ ? &api_ : nullptr;
    }

    void Release() noexcept {
        if (!vm_) return;
        JNIEnv* env = nullptr;
        bool attached = false;
        if (!AcquireEnv(&env, &attached)) return;
        if (bridgeClass_ && shutdownMethod_)
            env->CallStaticVoidMethod(bridgeClass_, shutdownMethod_);
        ClearException(env);
        if (activity_) env->DeleteGlobalRef(activity_);
        if (bridgeClass_) env->DeleteGlobalRef(bridgeClass_);
        activity_ = nullptr;
        bridgeClass_ = nullptr;
        ReleaseEnv(attached);
        vm_ = nullptr;
    }

private:
    static AndroidAdsJniBridge* Self(void* user) noexcept {
        return static_cast<AndroidAdsJniBridge*>(user);
    }

    static int32_t ReadyThunk(void* user) noexcept {
        auto* self = Self(user);
        if (!self || !self->bridgeClass_ || !self->readyMethod_) return 0;
        JNIEnv* env = nullptr; bool attached = false;
        if (!self->AcquireEnv(&env, &attached)) return 0;
        const jboolean ready = env->CallStaticBooleanMethod(self->bridgeClass_, self->readyMethod_);
        const bool ok = !env->ExceptionCheck() && ready == JNI_TRUE;
        self->ClearException(env); self->ReleaseEnv(attached);
        return ok ? 1 : 0;
    }
    static int32_t LoadThunk(void* user, const char* key, uint64_t id) noexcept {
        return Self(user) ? Self(user)->InvokeKeyId(Self(user)->loadMethod_, key, id) : 0;
    }
    static int32_t ShowThunk(void* user, const char* key, uint64_t id) noexcept {
        return Self(user) ? Self(user)->InvokeKeyId(Self(user)->showMethod_, key, id) : 0;
    }
    static int32_t DestroyThunk(void* user, const char* key) noexcept {
        return Self(user) ? Self(user)->InvokeKey(Self(user)->destroyMethod_, key) : 0;
    }
    static int32_t VisibleThunk(void* user, const char* key, int32_t value) noexcept {
        auto* self = Self(user);
        return self ? self->InvokeKeyBool(self->visibleMethod_, key, value != 0) : 0;
    }
    static int32_t ForegroundThunk(void* user, int32_t value) noexcept {
        auto* self = Self(user);
        if (!self || !self->bridgeClass_ || !self->foregroundMethod_) return 0;
        JNIEnv* env = nullptr; bool attached = false;
        if (!self->AcquireEnv(&env, &attached)) return 0;
        env->CallStaticVoidMethod(self->bridgeClass_, self->foregroundMethod_,
                                  static_cast<jboolean>(value != 0));
        const bool ok = !env->ExceptionCheck();
        self->ClearException(env); self->ReleaseEnv(attached);
        return ok ? 1 : 0;
    }
    static int32_t PollThunk(void* user, GpAndroidAdEventV1* out) noexcept {
        auto* self = Self(user);
        if (!self || !out || !self->bridgeClass_ || !self->pollMethod_) return -1;
        JNIEnv* env = nullptr; bool attached = false;
        if (!self->AcquireEnv(&env, &attached)) return -1;
        auto values = static_cast<jobjectArray>(
            env->CallStaticObjectMethod(self->bridgeClass_, self->pollMethod_));
        if (env->ExceptionCheck()) {
            self->ClearException(env); self->ReleaseEnv(attached); return -1;
        }
        if (!values) { self->ReleaseEnv(attached); return 0; }
        const jsize count = env->GetArrayLength(values);
        if (count < 7) {
            env->DeleteLocalRef(values); self->ReleaseEnv(attached); return -1;
        }
        GpAndroidAdEventV1 event{};
        event.struct_size = sizeof(event);
        self->CopyArrayString(env, values, 0, event.unit_key, sizeof(event.unit_key));
        event.request_id = self->ParseUnsigned(env, values, 1);
        event.event_type = static_cast<uint32_t>(self->ParseSigned(env, values, 2));
        event.error_code = self->ParseSigned(env, values, 3);
        event.reward_amount = self->ParseSigned(env, values, 4);
        self->CopyArrayString(env, values, 5, event.reward_item, sizeof(event.reward_item));
        self->CopyArrayString(env, values, 6, event.message, sizeof(event.message));
        env->DeleteLocalRef(values);
        self->ReleaseEnv(attached);
        *out = event;
        return 1;
    }
    static int32_t PrivacyOptionsThunk(void* user) noexcept {
        auto* self = Self(user);
        if (!self || !self->bridgeClass_ || !self->privacyOptionsMethod_) return 0;
        JNIEnv* env = nullptr; bool attached = false;
        if (!self->AcquireEnv(&env, &attached)) return 0;
        const jboolean accepted = env->CallStaticBooleanMethod(
            self->bridgeClass_, self->privacyOptionsMethod_);
        const bool ok = !env->ExceptionCheck() && accepted == JNI_TRUE;
        self->ClearException(env); self->ReleaseEnv(attached);
        return ok ? 1 : 0;
    }
    static int32_t PrivacyOptionsAvailableThunk(void* user) noexcept {
        auto* self = Self(user);
        if (!self || !self->bridgeClass_ || !self->privacyOptionsAvailableMethod_) return 0;
        JNIEnv* env = nullptr; bool attached = false;
        if (!self->AcquireEnv(&env, &attached)) return 0;
        const jboolean available = env->CallStaticBooleanMethod(
            self->bridgeClass_, self->privacyOptionsAvailableMethod_);
        const bool ok = !env->ExceptionCheck() && available == JNI_TRUE;
        self->ClearException(env); self->ReleaseEnv(attached);
        return ok ? 1 : 0;
    }
    static int32_t GameScreenThunk(void* user, const char* screenId) noexcept {
        auto* self = Self(user);
        return self ? self->InvokeScreen(self->gameScreenMethod_, screenId ? screenId : "") : 0;
    }
    static void ShutdownThunk(void* user) noexcept {
        auto* self = Self(user);
        if (self) self->Release();
    }

    int32_t InvokeKeyId(jmethodID method, const char* key, uint64_t id) noexcept {
        if (!method || !bridgeClass_ || !key || !*key || id == 0 ||
            id > static_cast<std::uint64_t>(std::numeric_limits<jlong>::max())) return 0;
        JNIEnv* env = nullptr; bool attached = false;
        if (!AcquireEnv(&env, &attached)) return 0;
        jstring value = env->NewStringUTF(key);
        if (value) env->CallStaticVoidMethod(bridgeClass_, method, value,
                                             static_cast<jlong>(id));
        const bool ok = value && !env->ExceptionCheck();
        ClearException(env);
        if (value) env->DeleteLocalRef(value);
        ReleaseEnv(attached);
        return ok ? 1 : 0;
    }
    int32_t InvokeKeyBool(jmethodID method, const char* key, bool value) noexcept {
        if (!method || !bridgeClass_ || !key || !*key) return 0;
        JNIEnv* env = nullptr; bool attached = false;
        if (!AcquireEnv(&env, &attached)) return 0;
        jstring text = env->NewStringUTF(key);
        if (text) env->CallStaticVoidMethod(bridgeClass_, method, text,
                                             static_cast<jboolean>(value));
        const bool ok = text && !env->ExceptionCheck();
        ClearException(env);
        if (text) env->DeleteLocalRef(text);
        ReleaseEnv(attached);
        return ok ? 1 : 0;
    }
    int32_t InvokeScreen(jmethodID method, const char* screenId) noexcept {
        if (!method || !bridgeClass_ || !screenId) return 0;
        JNIEnv* env = nullptr; bool attached = false;
        if (!AcquireEnv(&env, &attached)) return 0;
        jstring value = env->NewStringUTF(screenId);
        if (value) env->CallStaticVoidMethod(bridgeClass_, method, value);
        const bool ok = value && !env->ExceptionCheck();
        ClearException(env);
        if (value) env->DeleteLocalRef(value);
        ReleaseEnv(attached);
        return ok ? 1 : 0;
    }
    int32_t InvokeKey(jmethodID method, const char* key) noexcept {
        if (!method || !bridgeClass_ || !key || !*key) return 0;
        JNIEnv* env = nullptr; bool attached = false;
        if (!AcquireEnv(&env, &attached)) return 0;
        jstring value = env->NewStringUTF(key);
        if (value) env->CallStaticVoidMethod(bridgeClass_, method, value);
        const bool ok = value && !env->ExceptionCheck();
        ClearException(env);
        if (value) env->DeleteLocalRef(value);
        ReleaseEnv(attached);
        return ok ? 1 : 0;
    }
    bool AcquireEnv(JNIEnv** out, bool* attached) noexcept {
        *out = nullptr; *attached = false;
        if (!vm_) return false;
        const jint status = vm_->GetEnv(reinterpret_cast<void**>(out), JNI_VERSION_1_6);
        if (status == JNI_OK) return true;
        if (status != JNI_EDETACHED ||
            vm_->AttachCurrentThread(out, nullptr) != JNI_OK) return false;
        *attached = true;
        return true;
    }
    void ReleaseEnv(bool attached) noexcept {
        if (attached && vm_) vm_->DetachCurrentThread();
    }
    static void ClearException(JNIEnv* env) noexcept {
        if (env && env->ExceptionCheck()) {
            env->ExceptionDescribe();
            env->ExceptionClear();
        }
    }
    static void CopyArrayString(JNIEnv* env, jobjectArray values, jsize index,
                                char* destination, std::size_t capacity) noexcept {
        if (!destination || capacity == 0) return;
        destination[0] = '\0';
        auto value = static_cast<jstring>(env->GetObjectArrayElement(values, index));
        if (!value) return;
        const char* chars = env->GetStringUTFChars(value, nullptr);
        if (chars) {
            std::snprintf(destination, capacity, "%s", chars);
            env->ReleaseStringUTFChars(value, chars);
        }
        env->DeleteLocalRef(value);
    }
    static int32_t ParseSigned(JNIEnv* env, jobjectArray values, jsize index) noexcept {
        char text[32]{};
        CopyArrayString(env, values, index, text, sizeof(text));
        return static_cast<int32_t>(std::strtol(text, nullptr, 10));
    }
    static uint64_t ParseUnsigned(JNIEnv* env, jobjectArray values, jsize index) noexcept {
        char text[32]{};
        CopyArrayString(env, values, index, text, sizeof(text));
        return static_cast<uint64_t>(std::strtoull(text, nullptr, 10));
    }

    JavaVM* vm_{};
    jobject activity_{};
    jclass bridgeClass_{};
    jmethodID readyMethod_{};
    jmethodID loadMethod_{};
    jmethodID showMethod_{};
    jmethodID destroyMethod_{};
    jmethodID visibleMethod_{};
    jmethodID foregroundMethod_{};
    jmethodID pollMethod_{};
    jmethodID shutdownMethod_{};
    jmethodID privacyOptionsMethod_{};
    jmethodID privacyOptionsAvailableMethod_{};
    jmethodID gameScreenMethod_{};
    GpAndroidAdsApiV1 api_{};
};

} // namespace GPlatform::Runtime::Android
