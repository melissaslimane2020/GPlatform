#include "GPlatform/Audio/AndroidAudioDeviceC.h"
#include "GPlatform/Audio/AndroidAudioDevice.hpp"
#include <new>
#include <GPlatform/Audio/AudioEngine.hpp>

namespace {
struct AndroidAudioInstance final {
    GPlatform::Audio::AudioEngine engine;
    GPlatform::Audio::AndroidAudioDevice device;
    AndroidAudioInstance() : device(engine) {}
};
template<class F> int32_t Guard(F&& operation) noexcept {
    try { return operation() ? 1 : 0; } catch (...) { return 0; }
}
}
extern "C" {
uint32_t gplatform_android_audio_abi_version(void) { return 1; }
GpAndroidAudioHandle gplatform_android_audio_create(void) {
    try { return static_cast<GpAndroidAudioHandle>(new (std::nothrow) AndroidAudioInstance()); }
    catch (...) { return nullptr; }
}
void gplatform_android_audio_destroy(GpAndroidAudioHandle handle) {
    auto* instance = static_cast<AndroidAudioInstance*>(handle);
    if (!instance) return;
    instance->device.Stop();
    delete instance;
}
int32_t gplatform_android_audio_start(GpAndroidAudioHandle handle) {
    auto* instance = static_cast<AndroidAudioInstance*>(handle);
    return instance ? Guard([&] { return instance->device.Start(); }) : 0;
}
int32_t gplatform_android_audio_pause(GpAndroidAudioHandle handle) {
    auto* instance = static_cast<AndroidAudioInstance*>(handle);
    return instance ? (instance->device.SetApplicationPaused(true) ? 1 : 0) : 0;
}
int32_t gplatform_android_audio_resume(GpAndroidAudioHandle handle) {
    auto* instance = static_cast<AndroidAudioInstance*>(handle);
    return instance ? (instance->device.SetApplicationPaused(false) ? 1 : 0) : 0;
}
int32_t gplatform_android_audio_set_focus(GpAndroidAudioHandle handle, int32_t focused) {
    auto* instance = static_cast<AndroidAudioInstance*>(handle);
    return instance ? (instance->device.SetWindowFocused(focused != 0) ? 1 : 0) : 0;
}
int32_t gplatform_android_audio_stop(GpAndroidAudioHandle handle) {
    auto* instance = static_cast<AndroidAudioInstance*>(handle);
    if (!instance) return 0;
    instance->device.Stop();
    return 1;
}
int32_t gplatform_android_audio_get_format(GpAndroidAudioHandle handle, GpAndroidAudioFormat* out) {
    auto* instance = static_cast<AndroidAudioInstance*>(handle);
    if (!instance || !out || !instance->device.IsRunning()) return 0;
    const auto format = instance->device.OutputFormat();
    out->sampleRate = format.sampleRate;
    out->channels = format.channels;
    out->sampleFormat = static_cast<uint32_t>(format.sampleFormat);
    return format.IsValid() ? 1 : 0;
}
int32_t gplatform_android_audio_get_recovery(GpAndroidAudioHandle handle, GpAndroidAudioRecovery* out) {
    auto* instance = static_cast<AndroidAudioInstance*>(handle);
    if (!instance || !out) return 0;
    const auto stats = instance->device.RecoveryStats();
    out->attempts = stats.recoveryAttempts;
    out->successes = stats.successfulRecoveries;
    out->failures = stats.failedRecoveries;
    out->monitoring = stats.monitoring ? 1 : 0;
    out->deviceStarted = stats.deviceStarted ? 1 : 0;
    return 1;
}
}
