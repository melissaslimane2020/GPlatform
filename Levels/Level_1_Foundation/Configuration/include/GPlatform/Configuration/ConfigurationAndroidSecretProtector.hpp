#pragma once

#if defined(__ANDROID__)
#include <jni.h>

namespace GPlatform::Configuration::Platform {

// Must be called by the Android application host on a Java-attached thread
// before any Configuration file store loads or saves secrets.
bool InitializeAndroidSecretProtector(JNIEnv* environment, jobject applicationContext) noexcept;
void ShutdownAndroidSecretProtector() noexcept;

}
#endif
