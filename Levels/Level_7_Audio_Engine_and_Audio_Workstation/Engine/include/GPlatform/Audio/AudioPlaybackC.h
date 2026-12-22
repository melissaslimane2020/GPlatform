#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct GpAudioPlaybackEngine GpAudioPlaybackEngine;
// Opaque audio-runtime-wide generation token. Never reused after release or engine destruction.
typedef uint64_t GpAudioVoiceId;

typedef enum GpAudioPlaybackState {
    GP_AUDIO_READY = 0, GP_AUDIO_SCHEDULED = 1, GP_AUDIO_PLAYING = 2,
    GP_AUDIO_PAUSED = 3, GP_AUDIO_VIRTUALIZED = 4, GP_AUDIO_STOPPED = 5,
    GP_AUDIO_FINISHED = 6, GP_AUDIO_FAILED = 7, GP_AUDIO_INVALIDATED = 8
} GpAudioPlaybackState;

typedef struct GpAudioEngineConfig {
    uint32_t sample_rate;
    uint32_t channels;
    uint32_t max_voices;
    uint32_t max_buses;
    uint32_t timeline_buffer_frames;
    uint64_t memory_budget_bytes;
    uint8_t no_device;
} GpAudioEngineConfig;

typedef struct GpAudioPlayOptions {
    uint8_t stream;
    uint8_t looping;
    uint8_t spatialized;
    uint8_t stealable;
    uint8_t virtualizable;
    float volume;
    float pitch;
    float spatial_blend;
    float position[3];
    float direction[3];
    float velocity[3];
    float min_distance;
    float max_distance;
    float doppler_factor;
    float priority;
    uint64_t start_at_engine_frame;
    uint8_t schedule_start;
    const char* bus;
} GpAudioPlayOptions;

typedef struct GpAudioFormat {
    uint32_t sample_format;
    uint32_t sample_rate;
    uint32_t channels;
} GpAudioFormat;

// Source format is the original decoder format; mix format is the engine's
// internal negotiated float-PCM format. Device endpoint format is separate.
typedef struct GpAudioVoiceFormatInfo {
    GpAudioFormat source_format;
    GpAudioFormat mix_format;
} GpAudioVoiceFormatInfo;

typedef struct GpAudioVoiceLifecycleStats {
    uint64_t voices_created, voices_released, active_voices, peak_active_voices;
    uint64_t ready, scheduled, playing, paused, virtualized, stopped, finished, failed;
} GpAudioVoiceLifecycleStats;

typedef struct GpAudioMetadata {
    char title[256]; char artist[256]; char album[256]; char album_artist[256];
    char genre[128]; char comment[512]; char artwork_uri[512];
    uint32_t year; uint32_t track_number; uint32_t track_count;
    uint32_t disc_number; uint32_t disc_count; uint64_t duration_milliseconds;
} GpAudioMetadata;

typedef struct GpAudioPlaybackEvent {
    uint64_t sequence;
    uint32_t type;
    uint64_t engine_frame;
    uint64_t source_frame;
    char source_path[512];
    char error_message[256];
} GpAudioPlaybackEvent;

// Stable C ABI for native engine code and scripting-language FFI bindings.
void gp_audio_engine_config_init(GpAudioEngineConfig* config);
void gp_audio_play_options_init(GpAudioPlayOptions* options);
// Handles are opaque caller-owned tokens. Calls may race with destroy: destroy closes
// admission, waits for an operation already holding the engine lock, and shuts down the
// pinned control state. Repeated destroy and calls using a destroyed token are harmless
// (calls fail); token addresses are not reused during the process lifetime.
// Functions return 1 on success and 0 on invalid input, missing handles, or engine failure.
// Initialize option/config structs with the helpers before overriding individual fields.
int32_t gp_audio_engine_create(const GpAudioEngineConfig* config, GpAudioPlaybackEngine** out_engine);
void gp_audio_engine_destroy(GpAudioPlaybackEngine* engine);
int32_t gp_audio_engine_is_initialized(GpAudioPlaybackEngine* engine);
uint64_t gp_audio_engine_clock_frames(GpAudioPlaybackEngine* engine);
int32_t gp_audio_engine_read_pcm(GpAudioPlaybackEngine* engine, float* interleaved_output,
    uint64_t requested_frames, uint64_t* out_frames_read);
int32_t gp_audio_engine_get_mix_format(GpAudioPlaybackEngine* engine, GpAudioFormat* out_format);
int32_t gp_audio_engine_get_voice_lifecycle_stats(GpAudioPlaybackEngine* engine,
    GpAudioVoiceLifecycleStats* out_stats);
int32_t gp_audio_engine_set_master_volume(GpAudioPlaybackEngine* engine, float volume);
int32_t gp_audio_engine_set_listener(GpAudioPlaybackEngine* engine,
    const float position[3], const float direction[3], const float world_up[3], const float velocity[3]);

// Returns a runtime-wide generation token; released tokens never identify later voices.
int32_t gp_audio_play_file(GpAudioPlaybackEngine* engine, const char* utf8_path,
    const GpAudioPlayOptions* options, GpAudioVoiceId* out_voice);
int32_t gp_audio_voice_release(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice);
int32_t gp_audio_voice_play(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice);
int32_t gp_audio_voice_pause(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice);
int32_t gp_audio_voice_stop(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice);
int32_t gp_audio_voice_schedule_start(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice, uint64_t engine_frame);
int32_t gp_audio_voice_schedule_stop(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice, uint64_t engine_frame);
int32_t gp_audio_voice_seek(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice, uint64_t source_frame);
int32_t gp_audio_voice_get_cursor(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice, uint64_t* out_frame);
int32_t gp_audio_voice_get_length(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice, uint64_t* out_frames);
int32_t gp_audio_voice_get_state(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice, GpAudioPlaybackState* out_state);
int32_t gp_audio_voice_set_volume(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice, float volume);
int32_t gp_audio_voice_set_pitch(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice, float pitch);
int32_t gp_audio_voice_set_looping(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice, int32_t looping);
int32_t gp_audio_voice_set_loop_region(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice,
    uint64_t begin_frame, uint64_t end_frame);
int32_t gp_audio_voice_get_loop_region(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice,
    uint64_t* out_begin_frame, uint64_t* out_end_frame);
int32_t gp_audio_voice_clear_loop_region(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice);
int32_t gp_audio_voice_set_doppler(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice, float factor);
int32_t gp_audio_voice_set_spatial_blend(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice, float blend);
int32_t gp_audio_voice_set_priority(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice, float priority);
int32_t gp_audio_voice_set_stealable(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice, int32_t stealable);
int32_t gp_audio_voice_set_direction(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice, const float direction[3]);
int32_t gp_audio_voice_set_metadata(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice, const GpAudioMetadata* metadata);
int32_t gp_audio_voice_get_metadata(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice, GpAudioMetadata* out_metadata);
int32_t gp_audio_voice_set_position(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice, const float position[3]);
int32_t gp_audio_voice_set_velocity(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice, const float velocity[3]);
int32_t gp_audio_voice_get_source_format(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice, GpAudioFormat* out_format);
int32_t gp_audio_voice_get_format_info(GpAudioPlaybackEngine* engine, GpAudioVoiceId voice, GpAudioVoiceFormatInfo* out_format_info);
int32_t gp_audio_engine_drain_events(GpAudioPlaybackEngine* engine,
    GpAudioPlaybackEvent* events, uint32_t capacity, uint32_t* out_count);
int32_t gp_audio_engine_get_last_error(GpAudioPlaybackEngine* engine, char* buffer, uint32_t capacity);

#ifdef __cplusplus
}
#endif
