#include "GPlatform/Audio/AudioPlaybackC.h"
#include "GPlatform/Audio/AudioEngine.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

struct GpAudioPlaybackEngine {};

namespace {
using namespace GPlatform;
using namespace GPlatform::Audio;
struct GpAudioPlaybackEngineState {
    AudioEngine engine;
    std::mutex mutex;
    std::unordered_map<GpAudioVoiceId, AudioVoice> voices;
    bool closed = false;
};
std::mutex gAudioEngineRegistryMutex;
std::unordered_map<GpAudioPlaybackEngine*, std::shared_ptr<GpAudioPlaybackEngineState>> gAudioEngineRegistry;
// Keep opaque token addresses stable for the process lifetime to prevent pointer ABA.
std::vector<std::unique_ptr<GpAudioPlaybackEngine>> gAudioEngineTokens;
std::shared_ptr<GpAudioPlaybackEngineState> AcquireEngine(GpAudioPlaybackEngine* handle) noexcept {
    if (!handle) return {};
    std::scoped_lock lock(gAudioEngineRegistryMutex);
    const auto it = gAudioEngineRegistry.find(handle);
    return it == gAudioEngineRegistry.end() ? nullptr : it->second;
}
template<class F> int32_t Guard(F&& fn) noexcept {
    try { return fn() ? 1 : 0; } catch (...) { return 0; }
}
AudioVoice* FindVoice(GpAudioPlaybackEngineState& engine, GpAudioVoiceId id) noexcept {
    if (id == 0) return nullptr;
    const auto it = engine.voices.find(id);
    return it == engine.voices.end() ? nullptr : &it->second;
}
std::array<float, 3> Vector3(const float* value) {
    return {value[0], value[1], value[2]};
}
void CopyText(char* target, std::size_t capacity, const std::string& value) {
    if (!target || capacity == 0) return;
    const auto count = std::min(capacity - 1, value.size());
    std::memcpy(target, value.data(), count);
    target[count] = '\0';
}
std::string ReadText(const char* value, std::size_t capacity) {
    const char* end = std::find(value, value + capacity, '\0');
    return std::string(value, end);
}
AudioPlaybackMetadata ConvertMetadata(const GpAudioMetadata& value) {
    AudioPlaybackMetadata m{};
    m.title=ReadText(value.title,sizeof(value.title)); m.artist=ReadText(value.artist,sizeof(value.artist));
    m.album=ReadText(value.album,sizeof(value.album)); m.albumArtist=ReadText(value.album_artist,sizeof(value.album_artist));
    m.genre=ReadText(value.genre,sizeof(value.genre)); m.comment=ReadText(value.comment,sizeof(value.comment));
    m.artworkUri=ReadText(value.artwork_uri,sizeof(value.artwork_uri));
    m.year=value.year; m.trackNumber=value.track_number; m.trackCount=value.track_count;
    m.discNumber=value.disc_number; m.discCount=value.disc_count;
    m.durationMilliseconds=value.duration_milliseconds; return m;
}
void ConvertMetadata(const AudioPlaybackMetadata& m, GpAudioMetadata& value) {
    value = {};
    CopyText(value.title,sizeof(value.title),m.title); CopyText(value.artist,sizeof(value.artist),m.artist);
    CopyText(value.album,sizeof(value.album),m.album); CopyText(value.album_artist,sizeof(value.album_artist),m.albumArtist);
    CopyText(value.genre,sizeof(value.genre),m.genre); CopyText(value.comment,sizeof(value.comment),m.comment);
    CopyText(value.artwork_uri,sizeof(value.artwork_uri),m.artworkUri);
    value.year=m.year; value.track_number=m.trackNumber; value.track_count=m.trackCount;
    value.disc_number=m.discNumber; value.disc_count=m.discCount;
    value.duration_milliseconds=m.durationMilliseconds;
}
GpAudioFormat ConvertFormat(const AudioFormatInfo& value) {
    return {static_cast<uint32_t>(value.sampleFormat), value.sampleRate, value.channels};
}
}

extern "C" {
void gp_audio_engine_config_init(GpAudioEngineConfig* c) {
    if (!c) return;
    *c = {};
    c->sample_rate=48000; c->channels=2; c->max_voices=256; c->max_buses=64;
    c->timeline_buffer_frames=16384; c->memory_budget_bytes=512ull*1024ull*1024ull;
}
void gp_audio_play_options_init(GpAudioPlayOptions* o) {
    if (!o) return;
    *o = {};
    o->stealable=1; o->virtualizable=1; o->volume=1.0f; o->pitch=1.0f;
    o->spatial_blend=-1.0f; o->direction[2]=-1.0f; o->min_distance=1.0f;
    o->max_distance=100.0f; o->doppler_factor=1.0f; o->priority=1.0f;
    o->bus="Master";
}
int32_t gp_audio_engine_create(const GpAudioEngineConfig* config, GpAudioPlaybackEngine** out_engine) {
    if (!out_engine) return 0;
    *out_engine = nullptr;
    return Guard([&] {
        auto state = std::make_shared<GpAudioPlaybackEngineState>();
        AudioEngineConfig native{};
        if (config) {
            if (config->sample_rate) native.sampleRate = config->sample_rate;
            if (config->channels) native.channels = config->channels;
            if (config->max_voices) native.maxVoices = config->max_voices;
            if (config->max_buses) native.maxBuses = config->max_buses;
            if (config->timeline_buffer_frames) native.timelineBufferFrames = config->timeline_buffer_frames;
            if (config->memory_budget_bytes) native.memoryBudgetBytes = config->memory_budget_bytes;
            native.noDevice = config->no_device != 0;
        }
        if (!state->engine.Initialize(native)) return false;
        auto token = std::make_unique<GpAudioPlaybackEngine>();
        auto* handle = token.get();
        {
            std::scoped_lock lock(gAudioEngineRegistryMutex);
            gAudioEngineTokens.push_back(std::move(token));
            const auto [it, inserted] = gAudioEngineRegistry.emplace(handle, state);
            (void)it;
            if (!inserted) return false;
        }
        *out_engine = handle;
        return true;
    });
}
void gp_audio_engine_destroy(GpAudioPlaybackEngine* handle) {
    if (!handle) return;
    std::shared_ptr<GpAudioPlaybackEngineState> state;
    {
        std::scoped_lock lock(gAudioEngineRegistryMutex);
        const auto it = gAudioEngineRegistry.find(handle);
        if (it == gAudioEngineRegistry.end()) return;
        state = std::move(it->second);
        gAudioEngineRegistry.erase(it);
    }
    std::scoped_lock lock(state->mutex);
    state->closed = true;
    state->voices.clear();
    state->engine.Shutdown();
}
int32_t gp_audio_engine_is_initialized(GpAudioPlaybackEngine* engine) {
    return Guard([&] { if (!engine) return false; auto state = AcquireEngine(engine); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; return state->engine.IsInitialized(); });
}
uint64_t gp_audio_engine_clock_frames(GpAudioPlaybackEngine* engine) {
    if (!engine) return 0;
    try { auto state = AcquireEngine(engine); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; return state->engine.GetTimeInPcmFrames(); } catch (...) { return 0; }
}
int32_t gp_audio_engine_read_pcm(GpAudioPlaybackEngine* engine, float* output, uint64_t requested, uint64_t* read) {
    if (!engine || !output || !read || requested == 0 ||
        requested > MaxAudioPcmBufferFrames) return 0;
    return Guard([&] {
        auto state = AcquireEngine(engine); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false;
        const auto format = state->engine.GetOutputFormat();
        std::size_t samples = 0, bytes = 0;
        if (!TryGetAudioPcmBufferSize(format.sampleRate, format.channels,
                static_cast<std::size_t>(requested), samples, bytes)) return false;
        return state->engine.ReadPcmFrames(output, requested, *read);
    });
}
int32_t gp_audio_engine_get_mix_format(GpAudioPlaybackEngine* engine, GpAudioFormat* out) {
    if (!engine || !out) return 0;
    return Guard([&] { auto state = AcquireEngine(engine); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; *out = ConvertFormat(state->engine.GetOutputFormat()); return out->sample_rate != 0; });
}
int32_t gp_audio_engine_get_voice_lifecycle_stats(GpAudioPlaybackEngine* engine, GpAudioVoiceLifecycleStats* out) {
    if (!engine || !out) return 0;
    return Guard([&] {
        auto state = AcquireEngine(engine); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false;
        const auto s = state->engine.GetVoiceLifecycleStats();
        *out = {s.voicesCreated,s.voicesReleased,s.activeVoices,s.peakActiveVoices,
            s.readyVoices,s.scheduledVoices,s.playingVoices,s.pausedVoices,
            s.virtualizedVoices,s.stoppedVoices,s.finishedVoices,s.failedVoices};
        return true;
    });
}
int32_t gp_audio_engine_set_master_volume(GpAudioPlaybackEngine* engine, float volume) {
    if (!engine) return 0;
    return Guard([&] { auto state = AcquireEngine(engine); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; return state->engine.SetMasterVolume(volume); });
}
int32_t gp_audio_engine_set_listener(GpAudioPlaybackEngine* engine, const float p[3], const float d[3], const float u[3], const float v[3]) {
    if (!engine || !p || !d || !u || !v) return 0;
    return Guard([&] { auto state = AcquireEngine(engine); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; return state->engine.SetListener(Vector3(p), Vector3(d), Vector3(u), Vector3(v)); });
}
int32_t gp_audio_play_file(GpAudioPlaybackEngine* engine, const char* path, const GpAudioPlayOptions* options, GpAudioVoiceId* out) {
    if (!engine || !path || !*path || !out) return 0;
    *out = 0;
    return Guard([&] {
        auto state = AcquireEngine(engine); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false;
        AudioPlaybackOptions native{};
        if (options) {
            native.stream = options->stream != 0; native.looping = options->looping != 0;
            native.spatialized = options->spatialized != 0; native.stealable = options->stealable != 0;
            native.virtualizable = options->virtualizable != 0;
            native.volume = options->volume; native.pitch = options->pitch;
            native.spatialBlend = options->spatial_blend;
            native.position = Vector3(options->position); native.direction = Vector3(options->direction);
            native.velocity = Vector3(options->velocity);
            native.minDistance = options->min_distance; native.maxDistance = options->max_distance;
            native.dopplerFactor = options->doppler_factor; native.priority = options->priority;
            if (options->bus && *options->bus) native.bus = options->bus;
            if (options->schedule_start) native.startAtEngineFrame = options->start_at_engine_frame;
        }
        AudioVoice voice = state->engine.PlayFile(path, native);
        if (!voice) return false;
        // Use the same runtime-wide generation token as the native C++ handle.
        // A separate per-engine counter could alias stale IDs after wraparound.
        const auto id = voice.GetId();
        if (id == 0) {
            (void)voice.Release();
            return false;
        }
        try {
            const auto [it, inserted] = state->voices.emplace(id, voice);
            (void)it;
            if (!inserted) {
                (void)voice.Release();
                return false;
            }
        } catch (...) {
            (void)voice.Release();
            throw;
        }
        *out = id;
        return true;
    });
}
int32_t gp_audio_voice_release(GpAudioPlaybackEngine* engine, GpAudioVoiceId id) {
    if (!engine) return 0;
    return Guard([&] {
        auto state = AcquireEngine(engine); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false;
        auto it = state->voices.find(id);
        if (it == state->voices.end()) return false;
        const bool released = it->second.Release();
        state->voices.erase(it);
        return released;
    });
}
#define GP_VOICE_CALL(name, expression) \
int32_t name(GpAudioPlaybackEngine* engine, GpAudioVoiceId id) { \
    if (!engine) return 0; return Guard([&] { auto state = AcquireEngine(engine); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* voice = FindVoice(*state,id); return voice && (expression); }); }
GP_VOICE_CALL(gp_audio_voice_play, voice->Play())
GP_VOICE_CALL(gp_audio_voice_pause, voice->Pause())
GP_VOICE_CALL(gp_audio_voice_stop, voice->Stop())
#undef GP_VOICE_CALL
int32_t gp_audio_voice_schedule_start(GpAudioPlaybackEngine* e, GpAudioVoiceId id, uint64_t frame) {
    if (!e) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); return v && v->ScheduleStartAtEngineFrame(frame); });
}
int32_t gp_audio_voice_schedule_stop(GpAudioPlaybackEngine* e, GpAudioVoiceId id, uint64_t frame) {
    if (!e) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); return v && v->ScheduleStopAtEngineFrame(frame); });
}
int32_t gp_audio_voice_seek(GpAudioPlaybackEngine* e, GpAudioVoiceId id, uint64_t frame) {
    if (!e) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); return v && v->SeekToPcmFrame(frame); });
}
int32_t gp_audio_voice_get_cursor(GpAudioPlaybackEngine* e, GpAudioVoiceId id, uint64_t* out) {
    if (!e || !out) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); return v && v->GetCursorInPcmFrames(*out); });
}
int32_t gp_audio_voice_get_length(GpAudioPlaybackEngine* e, GpAudioVoiceId id, uint64_t* out) {
    if (!e || !out) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); return v && v->GetLengthInPcmFrames(*out); });
}
int32_t gp_audio_voice_get_state(GpAudioPlaybackEngine* e, GpAudioVoiceId id, GpAudioPlaybackState* out) {
    if (!e || !out) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); if(!v)return false; *out=static_cast<GpAudioPlaybackState>(v->GetPlaybackState()); return true; });
}
int32_t gp_audio_voice_set_volume(GpAudioPlaybackEngine* e, GpAudioVoiceId id, float value) {
    if (!e) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); return v && v->SetVolume(value); });
}
int32_t gp_audio_voice_set_pitch(GpAudioPlaybackEngine* e, GpAudioVoiceId id, float value) {
    if (!e) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); return v && v->SetPitch(value); });
}
int32_t gp_audio_voice_set_looping(GpAudioPlaybackEngine* e, GpAudioVoiceId id, int32_t enabled) {
    if (!e) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); return v && v->SetLooping(enabled != 0); });
}
int32_t gp_audio_voice_set_loop_region(GpAudioPlaybackEngine* e, GpAudioVoiceId id, uint64_t begin, uint64_t end) {
    if (!e) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); return v && v->SetLoopRegionInPcmFrames(begin,end); });
}
int32_t gp_audio_voice_get_loop_region(GpAudioPlaybackEngine* e, GpAudioVoiceId id, uint64_t* begin, uint64_t* end) {
    if (!e || !begin || !end) return 0;
    return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); return v && v->GetLoopRegionInPcmFrames(*begin,*end); });
}
int32_t gp_audio_voice_clear_loop_region(GpAudioPlaybackEngine* e, GpAudioVoiceId id) {
    if (!e) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); return v && v->ClearLoopRegion(); });
}
int32_t gp_audio_voice_set_doppler(GpAudioPlaybackEngine* e, GpAudioVoiceId id, float value) {
    if (!e) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); return v && v->SetDopplerFactor(value); });
}
int32_t gp_audio_voice_set_spatial_blend(GpAudioPlaybackEngine* e, GpAudioVoiceId id, float value) {
    if (!e) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); return v && v->SetSpatialBlend(value); });
}
int32_t gp_audio_voice_set_priority(GpAudioPlaybackEngine* e, GpAudioVoiceId id, float value) {
    if (!e) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); return v && v->SetPriority(value); });
}
int32_t gp_audio_voice_set_stealable(GpAudioPlaybackEngine* e, GpAudioVoiceId id, int32_t value) {
    if (!e) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); return v && v->SetStealable(value != 0); });
}
int32_t gp_audio_voice_set_direction(GpAudioPlaybackEngine* e, GpAudioVoiceId id, const float p[3]) {
    if (!e || !p) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); return v && v->SetDirection(Vector3(p)); });
}
int32_t gp_audio_voice_set_metadata(GpAudioPlaybackEngine* e, GpAudioVoiceId id, const GpAudioMetadata* metadata) {
    if (!e || !metadata) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); return v && v->SetMetadata(ConvertMetadata(*metadata)); });
}
int32_t gp_audio_voice_get_metadata(GpAudioPlaybackEngine* e, GpAudioVoiceId id, GpAudioMetadata* out) {
    if (!e || !out) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); if(!v)return false; ConvertMetadata(v->GetMetadata(),*out); return true; });
}
int32_t gp_audio_voice_set_position(GpAudioPlaybackEngine* e, GpAudioVoiceId id, const float p[3]) {
    if (!e || !p) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); return v && v->SetPosition(Vector3(p)); });
}
int32_t gp_audio_voice_set_velocity(GpAudioPlaybackEngine* e, GpAudioVoiceId id, const float p[3]) {
    if (!e || !p) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); return v && v->SetVelocity(Vector3(p)); });
}
int32_t gp_audio_voice_get_source_format(GpAudioPlaybackEngine* e, GpAudioVoiceId id, GpAudioFormat* out) {
    if (!e || !out) return 0; return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; auto* v=FindVoice(*state,id); AudioFormatInfo f{}; if(!v || !v->GetSourceFormat(f))return false; *out=ConvertFormat(f); return true; });
}
int32_t gp_audio_voice_get_format_info(GpAudioPlaybackEngine* e, GpAudioVoiceId id,
    GpAudioVoiceFormatInfo* out) {
    if (!e || !out) return 0;
    *out = {};
    return Guard([&] {
        auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false;
        auto* voice = FindVoice(*state, id);
        AudioVoiceFormatSnapshot snapshot{};
        if (!voice || !voice->GetFormatSnapshot(snapshot)) return false;
        out->source_format = ConvertFormat(snapshot.sourceFormat);
        out->mix_format = ConvertFormat(snapshot.mixFormat);
        return true;
    });
}
int32_t gp_audio_engine_drain_events(GpAudioPlaybackEngine* e, GpAudioPlaybackEvent* out, uint32_t capacity, uint32_t* count) {
    if (!e || (!out && capacity) || !count) return 0;
    return Guard([&] {
        auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false;
        const auto events=state->engine.DrainPlaybackEvents(capacity);
        *count=static_cast<uint32_t>(events.size());
        for (std::size_t i=0;i<events.size();++i) {
            auto& dst=out[i]; const auto& src=events[i];
            dst.sequence=src.sequence; dst.type=static_cast<uint32_t>(src.type);
            dst.engine_frame=src.engineFrame; dst.source_frame=src.sourceFrame;
            CopyText(dst.source_path,sizeof(dst.source_path),src.sourcePath);
            CopyText(dst.error_message,sizeof(dst.error_message),src.error.message);
        }
        return true;
    });
}
int32_t gp_audio_engine_get_last_error(GpAudioPlaybackEngine* e, char* buffer, uint32_t capacity) {
    if (!e || !buffer || capacity==0) return 0;
    return Guard([&] { auto state = AcquireEngine(e); if (!state) return false; std::scoped_lock lock(state->mutex); if (state->closed) return false; CopyText(buffer,capacity,state->engine.GetLastError()); return true; });
}
}
