#include "GPlatform/Configuration/ConfigurationAndroidSecretProtector.hpp"

#include <limits>
#include <mutex>
#include <string>

namespace GPlatform::Configuration::Platform {
namespace {
std::mutex gBridgeMutex;
JavaVM* gJavaVm{};
jobject gApplicationContext{};
jclass gBridgeClass{};
jmethodID gProtectMethod{};
jmethodID gUnprotectMethod{};

class ScopedEnvironment final {
public:
    JNIEnv* env{};
    bool attached{false};
    JavaVM* vm_{};

    explicit ScopedEnvironment(JavaVM* vm) noexcept : vm_(vm) {
        if (!vm_) return;
        const jint status = vm_->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
        if (status == JNI_OK) return;
        if (status != JNI_EDETACHED) { env = nullptr; return; }
        if (vm_->AttachCurrentThread(&env, nullptr) == JNI_OK) attached = true;
        else env = nullptr;
    }
    ~ScopedEnvironment() {
        if (attached && vm_) vm_->DetachCurrentThread();
    }
    explicit operator bool() const noexcept { return env != nullptr; }
};

void WipeByteArray(JNIEnv* env, jbyteArray value, jsize length) noexcept {
    if (!env || !value || length <= 0) return;
    const jbyte zeros[256]{};
    for (jsize offset = 0; offset < length;) {
        const jsize count = (length - offset) > 256 ? 256 : (length - offset);
        env->SetByteArrayRegion(value, offset, count, zeros);
        if (env->ExceptionCheck()) { env->ExceptionClear(); return; }
        offset += count;
    }
}

bool Transform(const std::string& input, std::string& output, bool encrypt,
              const std::string& providerId = {}) noexcept {
    output.clear();
    if (input.empty() || input.size() > static_cast<std::size_t>(std::numeric_limits<jsize>::max()))
        return false;
    std::lock_guard lock(gBridgeMutex);
    if (!gJavaVm || !gApplicationContext || !gBridgeClass) return false;
    ScopedEnvironment scoped(gJavaVm);
    if (!scoped) return false;
    JNIEnv* env = scoped.env;
    jbyteArray source = env->NewByteArray(static_cast<jsize>(input.size()));
    if (!source) { if (env->ExceptionCheck()) env->ExceptionClear(); return false; }
    env->SetByteArrayRegion(source, 0, static_cast<jsize>(input.size()),
                            reinterpret_cast<const jbyte*>(input.data()));
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        WipeByteArray(env, source, static_cast<jsize>(input.size()));
        env->DeleteLocalRef(source);
        return false;
    }
    const jmethodID method = encrypt ? gProtectMethod : gUnprotectMethod;
    jstring keyAlias = nullptr;
    if (!encrypt) {
        if (providerId == "android-keystore-aes-gcm-v1")
            keyAlias = env->NewStringUTF("gplatform.configuration.secret.v1");
        else if (providerId == "android-keystore-aes-gcm-v2")
            keyAlias = env->NewStringUTF("gplatform.configuration.secret.v2");
        if (!keyAlias) {
            if (env->ExceptionCheck()) env->ExceptionClear();
            WipeByteArray(env, source, static_cast<jsize>(input.size()));
            env->DeleteLocalRef(source);
            return false;
        }
    }
    auto result = static_cast<jbyteArray>(encrypt
        ? env->CallStaticObjectMethod(gBridgeClass, method, gApplicationContext, source)
        : env->CallStaticObjectMethod(gBridgeClass, method, gApplicationContext, source, keyAlias));
    if (keyAlias) env->DeleteLocalRef(keyAlias);
    if (env->ExceptionCheck() || !result) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        WipeByteArray(env, source, static_cast<jsize>(input.size()));
        if (result) {
            WipeByteArray(env, result, env->GetArrayLength(result));
            env->DeleteLocalRef(result);
        }
        env->DeleteLocalRef(source);
        return false;
    }
    const jsize length = env->GetArrayLength(result);
    if (length <= 0) {
        WipeByteArray(env, source, static_cast<jsize>(input.size()));
        WipeByteArray(env, result, length);
        WipeByteArray(env, source, static_cast<jsize>(input.size()));
        WipeByteArray(env, result, length);
        env->DeleteLocalRef(source);
        env->DeleteLocalRef(result);
        return false;
    }
    try {
        output.resize(static_cast<std::size_t>(length));
        env->GetByteArrayRegion(result, 0, length, reinterpret_cast<jbyte*>(output.data()));
    } catch (...) {
        output.clear();
        env->DeleteLocalRef(source);
        env->DeleteLocalRef(result);
        return false;
    }
    const bool failed = env->ExceptionCheck();
    if (failed) {
        env->ExceptionClear();
        output.clear();
    }
    // Wipe JNI byte arrays after copying; plaintext must not remain in Java heap
    // buffers longer than the bridge call.
    WipeByteArray(env, result, length);
    WipeByteArray(env, source, static_cast<jsize>(input.size()));
    env->DeleteLocalRef(source);
    env->DeleteLocalRef(result);
    return !failed && !output.empty();
}
}

const char* SecretProtectorId() noexcept { return "android-keystore-aes-gcm-v2"; }

bool InitializeAndroidSecretProtector(JNIEnv* env, jobject applicationContext) noexcept {
    if (!env || !applicationContext) return false;
    JavaVM* vm{};
    if (env->GetJavaVM(&vm) != JNI_OK || !vm) return false;

    jclass contextClass = env->GetObjectClass(applicationContext);
    if (!contextClass) return false;
    const jmethodID getClassLoader = env->GetMethodID(
        contextClass, "getClassLoader", "()Ljava/lang/ClassLoader;");
    jobject loader = getClassLoader ? env->CallObjectMethod(applicationContext, getClassLoader) : nullptr;
    env->DeleteLocalRef(contextClass);
    if (env->ExceptionCheck() || !loader) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        return false;
    }

    jclass loaderClass = env->GetObjectClass(loader);
    const jmethodID loadClass = loaderClass ? env->GetMethodID(
        loaderClass, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;") : nullptr;
    jstring className = env->NewStringUTF("com.gplatform.configuration.ConfigurationSecretBridge");
    auto bridgeLocal = (loadClass && className)
        ? static_cast<jclass>(env->CallObjectMethod(loader, loadClass, className)) : nullptr;
    if (className) env->DeleteLocalRef(className);
    if (loaderClass) env->DeleteLocalRef(loaderClass);
    env->DeleteLocalRef(loader);
    if (env->ExceptionCheck() || !bridgeLocal) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        return false;
    }

    const jmethodID protect = env->GetStaticMethodID(
        bridgeLocal, "protect", "(Landroid/content/Context;[B)[B");
    const jmethodID unprotect = env->GetStaticMethodID(
        bridgeLocal, "unprotect", "(Landroid/content/Context;[BLjava/lang/String;)[B");
    if (!protect || !unprotect || env->ExceptionCheck()) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        env->DeleteLocalRef(bridgeLocal);
        return false;
    }

    jobject contextGlobal = env->NewGlobalRef(applicationContext);
    jclass bridgeGlobal = static_cast<jclass>(env->NewGlobalRef(bridgeLocal));
    env->DeleteLocalRef(bridgeLocal);
    if (!contextGlobal || !bridgeGlobal) {
        if (contextGlobal) env->DeleteGlobalRef(contextGlobal);
        if (bridgeGlobal) env->DeleteGlobalRef(bridgeGlobal);
        return false;
    }

    std::lock_guard lock(gBridgeMutex);
    if (gApplicationContext) env->DeleteGlobalRef(gApplicationContext);
    if (gBridgeClass) env->DeleteGlobalRef(gBridgeClass);
    gJavaVm = vm;
    gApplicationContext = contextGlobal;
    gBridgeClass = bridgeGlobal;
    gProtectMethod = protect;
    gUnprotectMethod = unprotect;
    return true;
}

void ShutdownAndroidSecretProtector() noexcept {
    std::lock_guard lock(gBridgeMutex);
    if (!gJavaVm) return;
    ScopedEnvironment scoped(gJavaVm);
    if (scoped) {
        if (gApplicationContext) scoped.env->DeleteGlobalRef(gApplicationContext);
        if (gBridgeClass) scoped.env->DeleteGlobalRef(gBridgeClass);
    }
    gApplicationContext = nullptr;
    gBridgeClass = nullptr;
    gProtectMethod = nullptr;
    gUnprotectMethod = nullptr;
    gJavaVm = nullptr;
}

bool ProtectSecret(const std::string& input, std::string& output) {
    return Transform(input, output, true);
}

bool UnprotectSecret(const std::string& input, const std::string& providerId,
                      std::string& output) {
    if (providerId != "android-keystore-aes-gcm-v1" &&
        providerId != "android-keystore-aes-gcm-v2") return false;
    return Transform(input, output, false, providerId);
}

}
