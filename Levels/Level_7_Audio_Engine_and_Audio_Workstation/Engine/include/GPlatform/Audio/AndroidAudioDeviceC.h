#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef void* GpAndroidAudioHandle;
typedef struct GpAndroidAudioFormat { uint32_t sampleRate; uint32_t channels; uint32_t sampleFormat; } GpAndroidAudioFormat;
typedef struct GpAndroidAudioRecovery { uint64_t attempts; uint64_t successes; uint64_t failures; int32_t monitoring; int32_t deviceStarted; } GpAndroidAudioRecovery;
uint32_t gplatform_android_audio_abi_version(void);
GpAndroidAudioHandle gplatform_android_audio_create(void);
void gplatform_android_audio_destroy(GpAndroidAudioHandle handle);
int32_t gplatform_android_audio_start(GpAndroidAudioHandle handle);
int32_t gplatform_android_audio_pause(GpAndroidAudioHandle handle);
int32_t gplatform_android_audio_resume(GpAndroidAudioHandle handle);
int32_t gplatform_android_audio_set_focus(GpAndroidAudioHandle handle, int32_t focused);
int32_t gplatform_android_audio_stop(GpAndroidAudioHandle handle);
int32_t gplatform_android_audio_get_format(GpAndroidAudioHandle handle, GpAndroidAudioFormat* out);
int32_t gplatform_android_audio_get_recovery(GpAndroidAudioHandle handle, GpAndroidAudioRecovery* out);
#ifdef __cplusplus
}
#endif
