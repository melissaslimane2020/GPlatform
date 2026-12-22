#include "GPlatform/Audio/AudioPlaybackC.h"
#include "GPlatform/Audio/AudioEngine.hpp"
#include "GPlatform/Audio/Detail/AudioIdentity.hpp"

#include <atomic>
#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <thread>
#include <vector>
#include <system_error>

namespace {

void WriteU16(std::ofstream& stream, std::uint16_t value) {
    const char bytes[] = {
        static_cast<char>(value & 0xffu),
        static_cast<char>((value >> 8u) & 0xffu)
    };
    stream.write(bytes, sizeof(bytes));
}

void WriteU32(std::ofstream& stream, std::uint32_t value) {
    const char bytes[] = {
        static_cast<char>(value & 0xffu),
        static_cast<char>((value >> 8u) & 0xffu),
        static_cast<char>((value >> 16u) & 0xffu),
        static_cast<char>((value >> 24u) & 0xffu)
    };
    stream.write(bytes, sizeof(bytes));
}

std::filesystem::path CreateSilentWaveFile() {
    const auto path = std::filesystem::temp_directory_path() /
        "gplatform_audio_stable_identity_test.wav";
    constexpr std::uint32_t sampleRate = 48000;
    constexpr std::uint16_t channels = 1;
    constexpr std::uint16_t bitsPerSample = 16;
    constexpr std::uint32_t frames = 480;
    constexpr std::uint32_t dataBytes = frames * channels * (bitsPerSample / 8);

    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    assert(stream.good());
    stream.write("RIFF", 4);
    WriteU32(stream, 36u + dataBytes);
    stream.write("WAVE", 4);
    stream.write("fmt ", 4);
    WriteU32(stream, 16);
    WriteU16(stream, 1);
    WriteU16(stream, channels);
    WriteU32(stream, sampleRate);
    WriteU32(stream, sampleRate * channels * (bitsPerSample / 8));
    WriteU16(stream, channels * (bitsPerSample / 8));
    WriteU16(stream, bitsPerSample);
    stream.write("data", 4);
    WriteU32(stream, dataBytes);
    for (std::uint32_t i = 0; i < frames; ++i) WriteU16(stream, 0);
    stream.close();
    assert(stream.good());
    return path;
}

} // namespace

int main() {
    using GPlatform::Audio::Detail::AllocateMonotonicAudioIdentity;

    // The exhaustion boundary is deterministic: UINT64_MAX is issued once,
    // then zero remains the permanent invalid/exhausted result.
    std::atomic<std::uint64_t> boundary{
        (std::numeric_limits<std::uint64_t>::max)() - 1};
    assert(AllocateMonotonicAudioIdentity(boundary) ==
        (std::numeric_limits<std::uint64_t>::max)() - 1);
    assert(AllocateMonotonicAudioIdentity(boundary) ==
        (std::numeric_limits<std::uint64_t>::max)());
    assert(AllocateMonotonicAudioIdentity(boundary) == 0);
    assert(AllocateMonotonicAudioIdentity(boundary) == 0);

    // The mutex-protected allocator used by public request handles has the
    // same no-wrap boundary behavior.
    std::uint64_t lockedBoundary = (std::numeric_limits<std::uint64_t>::max)() - 1;
    assert(AllocateMonotonicAudioIdentity(lockedBoundary) ==
        (std::numeric_limits<std::uint64_t>::max)() - 1);
    assert(AllocateMonotonicAudioIdentity(lockedBoundary) ==
        (std::numeric_limits<std::uint64_t>::max)());
    assert(AllocateMonotonicAudioIdentity(lockedBoundary) == 0);

    const auto wavePath = CreateSilentWaveFile();
    const auto encodedPath = wavePath.u8string();
    const std::string utf8Path(
        reinterpret_cast<const char*>(encodedPath.data()), encodedPath.size());

    GpAudioEngineConfig config{};
    gp_audio_engine_config_init(&config);
    config.no_device = 1;
    config.max_voices = 8;

    GpAudioPlayOptions options{};
    gp_audio_play_options_init(&options);

    GpAudioPlaybackEngine* firstEngine = nullptr;
    GpAudioPlaybackEngine* secondEngine = nullptr;
    assert(gp_audio_engine_create(&config, &firstEngine) == 1);
    assert(firstEngine != nullptr);
    assert(gp_audio_engine_create(&config, &secondEngine) == 1);
    assert(secondEngine != nullptr);

    GpAudioVoiceId oldId = 0;
    assert(gp_audio_play_file(firstEngine, utf8Path.c_str(), &options, &oldId) == 1);
    assert(oldId != 0);
    assert(gp_audio_voice_release(firstEngine, oldId) == 1);
    assert(gp_audio_voice_play(firstEngine, oldId) == 0);

    GpAudioVoiceId replacementId = 0;
    assert(gp_audio_play_file(firstEngine, utf8Path.c_str(), &options, &replacementId) == 1);
    assert(replacementId != 0);
    assert(replacementId != oldId);
    assert(gp_audio_voice_set_volume(firstEngine, oldId, 0.0f) == 0);
    assert(gp_audio_voice_set_volume(firstEngine, replacementId, 0.5f) == 1);

    // IDs are runtime-wide, not local counters that restart for each C ABI engine.
    GpAudioVoiceId otherEngineId = 0;
    assert(gp_audio_play_file(secondEngine, utf8Path.c_str(), &options, &otherEngineId) == 1);
    assert(otherEngineId != 0);
    assert(otherEngineId != oldId);
    assert(otherEngineId != replacementId);
    GpAudioPlaybackState otherEngineState = GP_AUDIO_INVALIDATED;
    assert(gp_audio_voice_get_state(secondEngine, oldId, &otherEngineState) == 0);
    assert(gp_audio_voice_get_state(secondEngine, otherEngineId, &otherEngineState) == 1);

    assert(gp_audio_voice_release(firstEngine, replacementId) == 1);
    // C ABI engine handles pin their control block for every call. Destroy closes
    // admission and waits for operations already inside the control plane; racing and
    // post-destroy calls fail without dereferencing freed engine storage.
    GpAudioPlaybackEngine* racingEngine = nullptr;
    assert(gp_audio_engine_create(&config, &racingEngine) == 1);
    assert(racingEngine != nullptr);
    GpAudioVoiceId racingVoice = 0;
    assert(gp_audio_play_file(racingEngine, utf8Path.c_str(), &options, &racingVoice) == 1);
    std::atomic<bool> keepCalling{true};
    std::atomic<std::uint32_t> readyCallers{0};
    std::vector<std::thread> callers;
    for (int worker = 0; worker < 4; ++worker) {
        callers.emplace_back([&] {
            readyCallers.fetch_add(1, std::memory_order_release);
            while (keepCalling.load(std::memory_order_acquire)) {
                (void)gp_audio_engine_is_initialized(racingEngine);
                (void)gp_audio_engine_clock_frames(racingEngine);
                (void)gp_audio_voice_set_volume(racingEngine, racingVoice, 0.5f);
                GpAudioPlaybackState state = GP_AUDIO_INVALIDATED;
                (void)gp_audio_voice_get_state(racingEngine, racingVoice, &state);
            }
        });
    }
    while (readyCallers.load(std::memory_order_acquire) != 4) std::this_thread::yield();
    gp_audio_engine_destroy(racingEngine);
    assert(gp_audio_engine_is_initialized(racingEngine) == 0);
    assert(gp_audio_voice_play(racingEngine, racingVoice) == 0);
    GpAudioPlaybackEngine* successorEngine = nullptr;
    assert(gp_audio_engine_create(&config, &successorEngine) == 1);
    assert(successorEngine != nullptr && successorEngine != racingEngine);
    assert(gp_audio_engine_is_initialized(racingEngine) == 0);
    assert(gp_audio_engine_is_initialized(successorEngine) == 1);
    GpAudioPlaybackState successorState = GP_AUDIO_INVALIDATED;
    assert(gp_audio_voice_get_state(successorEngine, racingVoice, &successorState) == 0);
    gp_audio_engine_destroy(successorEngine);
    gp_audio_engine_destroy(racingEngine);
    keepCalling.store(false, std::memory_order_release);
    for (auto& caller : callers) caller.join();

    assert(gp_audio_voice_release(secondEngine, otherEngineId) == 1);
    gp_audio_engine_destroy(firstEngine);
    gp_audio_engine_destroy(secondEngine);

    // Request IDs and bus-command generations must survive shutdown/reinitialize.
    GPlatform::Audio::AudioEngine nativeEngine;
    GPlatform::Audio::AudioEngineConfig nativeConfig{};
    nativeConfig.noDevice = true;
    assert(nativeEngine.Initialize(nativeConfig));
    const auto oldBusHandle = nativeEngine.GetBusCommandHandle("Master");
    const auto oldRequestId = nativeEngine.QueueVoicePlayback(wavePath);
    assert(oldBusHandle);
    assert(oldRequestId != 0);
    nativeEngine.Shutdown();

    assert(nativeEngine.Initialize(nativeConfig));
    const auto newBusHandle = nativeEngine.GetBusCommandHandle("Master");
    const auto newRequestId = nativeEngine.QueueVoicePlayback(wavePath);
    assert(newBusHandle);
    assert(newRequestId != 0);
    assert(newRequestId != oldRequestId);
    assert(newBusHandle.generation != oldBusHandle.generation);
    assert(!nativeEngine.CancelVoicePlaybackRequest(oldRequestId));
    assert(nativeEngine.CancelVoicePlaybackRequest(newRequestId));
    assert(nativeEngine.SubmitBusDspGainCommand(oldBusHandle, 0.25f) ==
        GPlatform::Audio::AudioCommandSubmissionResult::InvalidTarget);
    assert(nativeEngine.SubmitBusDspGainCommand(newBusHandle, 0.75f) ==
        GPlatform::Audio::AudioCommandSubmissionResult::Accepted);
    nativeEngine.Shutdown();

    std::error_code ignored;
    std::filesystem::remove(wavePath, ignored);
    return 0;
}
