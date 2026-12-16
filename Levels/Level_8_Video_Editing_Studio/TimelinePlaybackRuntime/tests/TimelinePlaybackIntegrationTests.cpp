#include "GPlatform/Timeline/TimelinePlaybackScheduler.hpp"
#include "GPlatform/Timeline/TimelinePlaybackRuntime.hpp"
#include "GPlatform/Renderer/D3D11Viewport.hpp"
#include "GPlatform/Project/AssetRegistry.hpp"
#include "GPlatform/Audio/AudioEngine.hpp"

#include <Windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <thread>
#include <unordered_map>
#include <vector>

namespace
{
    using Microsoft::WRL::ComPtr;
    constexpr std::uint32_t SampleRate = 48000;
    constexpr std::uint32_t Width = 320;
    constexpr std::uint32_t Height = 180;

    void WriteU16(std::ofstream& out, std::uint16_t value)
    {
        const char bytes[]{static_cast<char>(value & 0xff), static_cast<char>((value >> 8) & 0xff)};
        out.write(bytes, sizeof(bytes));
    }
    void WriteU32(std::ofstream& out, std::uint32_t value)
    {
        const char bytes[]{static_cast<char>(value & 0xff), static_cast<char>((value >> 8) & 0xff),
            static_cast<char>((value >> 16) & 0xff), static_cast<char>((value >> 24) & 0xff)};
        out.write(bytes, sizeof(bytes));
    }

    bool CreateWave(const std::filesystem::path& path, double frequency)
    {
        constexpr std::uint16_t channels = 2, bits = 16;
        constexpr std::uint32_t frames = SampleRate * 2;
        constexpr std::uint32_t bytes = frames * channels * (bits / 8);
        std::ofstream out(path, std::ios::binary);
        if (!out) return false;
        out.write("RIFF", 4); WriteU32(out, 36 + bytes); out.write("WAVE", 4);
        out.write("fmt ", 4); WriteU32(out, 16); WriteU16(out, 1); WriteU16(out, channels);
        WriteU32(out, SampleRate); WriteU32(out, SampleRate * channels * (bits / 8));
        WriteU16(out, channels * (bits / 8)); WriteU16(out, bits);
        out.write("data", 4); WriteU32(out, bytes);
        for (std::uint32_t i = 0; i < frames; ++i)
        {
            const auto value = static_cast<std::int16_t>(
                std::sin(2.0 * 3.141592653589793 * frequency * i / SampleRate) * 10000.0);
            WriteU16(out, static_cast<std::uint16_t>(value));
            WriteU16(out, static_cast<std::uint16_t>(value));
        }
        return static_cast<bool>(out);
    }

    bool CreateVideoMp4(const std::filesystem::path& path)
    {
        ComPtr<IMFSinkWriter> writer;
        HRESULT hr = MFCreateSinkWriterFromURL(path.c_str(), nullptr, nullptr, &writer);
        if (FAILED(hr)) return false;

        ComPtr<IMFMediaType> outputType;
        hr = MFCreateMediaType(&outputType);
        if (FAILED(hr)) return false;
        if (FAILED(outputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video)) ||
            FAILED(outputType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264)) ||
            FAILED(outputType->SetUINT32(MF_MT_AVG_BITRATE, 500000)) ||
            FAILED(outputType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive)) ||
            FAILED(MFSetAttributeSize(outputType.Get(), MF_MT_FRAME_SIZE, Width, Height)) ||
            FAILED(MFSetAttributeRatio(outputType.Get(), MF_MT_FRAME_RATE, 30, 1)) ||
            FAILED(MFSetAttributeRatio(outputType.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1)))
            return false;

        DWORD streamIndex = 0;
        if (FAILED(writer->AddStream(outputType.Get(), &streamIndex))) return false;

        ComPtr<IMFMediaType> inputType;
        hr = MFCreateMediaType(&inputType);
        if (FAILED(hr)) return false;
        if (FAILED(inputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video)) ||
            FAILED(inputType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32)) ||
            FAILED(inputType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive)) ||
            FAILED(inputType->SetUINT32(MF_MT_DEFAULT_STRIDE, Width * 4)) ||
            FAILED(MFSetAttributeSize(inputType.Get(), MF_MT_FRAME_SIZE, Width, Height)) ||
            FAILED(MFSetAttributeRatio(inputType.Get(), MF_MT_FRAME_RATE, 30, 1)) ||
            FAILED(MFSetAttributeRatio(inputType.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1)) ||
            FAILED(writer->SetInputMediaType(streamIndex, inputType.Get(), nullptr)) ||
            FAILED(writer->BeginWriting()))
            return false;

        constexpr LONGLONG frameDuration = 10'000'000 / 30;
        for (LONGLONG frameIndex = 0; frameIndex < 60; ++frameIndex)
        {
            ComPtr<IMFMediaBuffer> buffer;
            ComPtr<IMFSample> sample;
            const DWORD byteCount = Width * Height * 4;
            if (FAILED(MFCreateMemoryBuffer(byteCount, &buffer))) return false;
            BYTE* pixels = nullptr;
            DWORD maximum = 0, current = 0;
            if (FAILED(buffer->Lock(&pixels, &maximum, &current))) return false;
            for (std::uint32_t y = 0; y < Height; ++y)
                for (std::uint32_t x = 0; x < Width; ++x)
                {
                    const auto offset = (static_cast<std::size_t>(y) * Width + x) * 4;
                    pixels[offset + 0] = static_cast<BYTE>((x + frameIndex * 3) & 0xff);
                    pixels[offset + 1] = static_cast<BYTE>((y + frameIndex * 5) & 0xff);
                    pixels[offset + 2] = static_cast<BYTE>((x + y) & 0xff);
                    pixels[offset + 3] = 0xff;
                }
            buffer->Unlock();
            if (FAILED(buffer->SetCurrentLength(byteCount)) ||
                FAILED(MFCreateSample(&sample)) ||
                FAILED(sample->AddBuffer(buffer.Get())) ||
                FAILED(sample->SetSampleTime(frameIndex * frameDuration)) ||
                FAILED(sample->SetSampleDuration(frameDuration)) ||
                FAILED(writer->WriteSample(streamIndex, sample.Get())))
                return false;
        }
        return SUCCEEDED(writer->Finalize());
    }

    bool WaitForVideo(GPlatform::Timeline::TimelinePlaybackScheduler& scheduler,
        const GPlatform::Timeline::ActiveClip& clip, GPlatform::Media::DecodedSample& frame)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (std::chrono::steady_clock::now() < deadline)
        {
            if (scheduler.TryGetVideoFrame(clip, frame)) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return false;
    }
}

int main()
{
    using namespace GPlatform;
    using namespace GPlatform::Timeline;
    const auto root = std::filesystem::temp_directory_path() /
        (L"GPlatformTimelinePlayback_" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    const auto assetRoot = root / L"Assets";
    std::filesystem::create_directories(assetRoot);
    const auto videoPath = assetRoot / L"two_clips.mp4";
    const auto audioOne = assetRoot / L"audio_one.wav";
    const auto audioTwo = assetRoot / L"audio_two.wav";

    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool comInitialized = SUCCEEDED(comResult);
    if (!comInitialized && comResult != RPC_E_CHANGED_MODE) return 1;
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_FULL))) return 77;
    if (!CreateWave(audioOne, 440.0) || !CreateWave(audioTwo, 660.0) || !CreateVideoMp4(videoPath))
    {
        (void)MFShutdown();
        if (comInitialized) CoUninitialize();
        std::filesystem::remove_all(root);
        return 77; // The Windows image does not expose a usable H.264 sink-writer encoder.
    }

    TimelineEngine timeline;
    assert(timeline.SetDuration(2 * TicksPerSecond));
    const auto videoTrackA = timeline.AddTrack(TrackType::Video, "Video A");
    const auto videoTrackB = timeline.AddTrack(TrackType::Video, "Video B");
    const auto audioTrackA = timeline.AddTrack(TrackType::Audio, "Audio A");
    const auto audioTrackB = timeline.AddTrack(TrackType::Audio, "Audio B");
    assert(videoTrackA && videoTrackB && audioTrackA && audioTrackB);
    assert(timeline.AddClip(*videoTrackA, "video", 0, 2 * TicksPerSecond, 0));
    assert(timeline.AddClip(*videoTrackB, "video", 0, 2 * TicksPerSecond, 0));
    assert(timeline.AddClip(*audioTrackA, "audio-a", 0, 2 * TicksPerSecond, 0));
    assert(timeline.AddClip(*audioTrackB, "audio-b", 0, 2 * TicksPerSecond, 0));

    PlaybackController playback(timeline);
    assert(playback.Play());
    const auto snapshot = playback.Snapshot();
    assert(snapshot.activeClips.size() == 4);

    const std::unordered_map<std::string, std::filesystem::path> assets{
        {"video", videoPath}, {"audio-a", audioOne}, {"audio-b", audioTwo}
    };
    TimelinePlaybackScheduler scheduler([&](const std::string& id) {
        const auto found = assets.find(id);
        return found == assets.end() ? std::filesystem::path{} : found->second;
    });
    if (!scheduler.Update(snapshot) || scheduler.ActiveDecoderCount() != 4)
    {
        scheduler.Shutdown();
        (void)MFShutdown();
        if (comInitialized) CoUninitialize();
        std::filesystem::remove_all(root);
        return 2;
    }

    std::size_t videoFrames = 0;
    for (const auto& clip : snapshot.activeClips)
    {
        if (clip.track.type != TrackType::Video) continue;
        Media::DecodedSample frame;
        if (WaitForVideo(scheduler, clip, frame) &&
            frame.kind == Media::DecoderStreamKind::Video &&
            frame.width == Width && frame.height == Height && !frame.data.empty())
            ++videoFrames;
    }
    if (videoFrames != 2)
    {
        scheduler.Shutdown();
        (void)MFShutdown();
        if (comInitialized) CoUninitialize();
        std::filesystem::remove_all(root);
        return 3;
    }

    Audio::TimelineAudioMixer mixer;
    mixer.AnchorDeviceClock(0, 0, SampleRate);
    if (scheduler.PumpAudio(mixer, 8) < 2)
    {
        scheduler.Shutdown();
        (void)MFShutdown();
        if (comInitialized) CoUninitialize();
        std::filesystem::remove_all(root);
        return 4;
    }
    std::array<float, 1024 * 2> mixed{};
    mixer.Mix(mixed.data(), 1024, SampleRate, 0);
    bool audible = false;
    for (const float value : mixed)
        if (std::isfinite(value) && std::abs(value) > 0.0001f) { audible = true; break; }
    const auto stats = mixer.GetStats();

    Audio::AudioEngine audioEngine;
    Audio::AudioEngineConfig audioConfig;
    audioConfig.noDevice = true;
    Audio::TimelineAudioOutputBridge outputBridge(audioEngine, mixer, SampleRate);
    if (!audioEngine.Initialize(audioConfig) ||
        audioEngine.GetSampleRate() != SampleRate || audioEngine.GetChannels() != 2 ||
        !outputBridge.Attach(snapshot) || !outputBridge.IsAttached() ||
        audioEngine.GetTimelineDeviceFramePosition() != 0)
    {
        outputBridge.Detach();
        audioEngine.Shutdown();
        scheduler.Shutdown();
        (void)MFShutdown();
        if (comInitialized) CoUninitialize();
        std::filesystem::remove_all(root);
        return 6;
    }
    outputBridge.Synchronize(snapshot);
    const auto bridgeSync = outputBridge.GetSynchronizationStats();
    if (!bridgeSync.synchronized || bridgeSync.driftTicks != 0 ||
        bridgeSync.resynchronizationCount == 0 || bridgeSync.correctionPpm != 0)
    {
        outputBridge.Detach();
        audioEngine.Shutdown();
        scheduler.Shutdown();
        (void)MFShutdown();
        if (comInitialized) CoUninitialize();
        std::filesystem::remove_all(root);
        return 7;
    }
    outputBridge.Detach();
    audioEngine.Shutdown();

    bool unifiedRuntimePassed = false;
    {
        Project::AssetRegistry registry;
        const bool indexed = registry.Scan(root, L"Assets");
        const auto* runtimeVideoAsset = registry.FindByPath(std::filesystem::path(L"Assets/two_clips.mp4"));
        const auto* runtimeAudioAsset = registry.FindByPath(std::filesystem::path(L"Assets/audio_one.wav"));
        Audio::AudioEngine runtimeAudio;
        Audio::AudioEngineConfig runtimeAudioConfig;
        runtimeAudioConfig.noDevice = true;
        Audio::TimelineAudioMixer runtimeMixer;
        Renderer::D3D11Viewport viewport;
        TimelineEngine runtimeTimeline;
        const auto runtimeVideoTrack = runtimeTimeline.AddTrack(TrackType::Video, "Runtime video");
        const auto runtimeAudioTrack = runtimeTimeline.AddTrack(TrackType::Audio, "Runtime audio");
        const bool clipsAdded = runtimeVideoAsset && runtimeAudioAsset &&
            runtimeVideoTrack && runtimeAudioTrack &&
            runtimeTimeline.SetDuration(10 * TicksPerSecond) &&
            runtimeTimeline.AddClip(*runtimeVideoTrack, runtimeVideoAsset->id, 0, 2 * TicksPerSecond, 0).has_value() &&
            runtimeTimeline.AddClip(*runtimeAudioTrack, runtimeAudioAsset->id, 0, 2 * TicksPerSecond, 0).has_value();
        if (indexed && clipsAdded && runtimeAudio.Initialize(runtimeAudioConfig))
        {
            TimelinePlaybackRuntime runtime(runtimeTimeline, registry, root, runtimeAudio,
                runtimeMixer, viewport);
            if (runtime.Initialize() && runtime.Play())
            {
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
                std::size_t submittedAudio = 0, submittedVideo = 0;
                while (std::chrono::steady_clock::now() < deadline &&
                    (submittedAudio == 0 || submittedVideo == 0))
                {
                    const auto update = runtime.Update();
                    submittedAudio += update.audioBlocksSubmitted;
                    submittedVideo += update.videoFramesSubmitted;
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                const auto runtimeStatus = runtime.Update();
                unifiedRuntimePassed = submittedAudio > 0 && submittedVideo > 0 &&
                    runtime.Snapshot().state == PlaybackState::Playing &&
                    runtimeStatus.synchronization.synchronized &&
                    std::isfinite(runtimeStatus.synchronization.driftMilliseconds);
                runtime.Stop();
                (void)runtime.Update();
                runtime.DetachViewport();
                runtime.Shutdown();
            }
        }
        runtimeAudio.Shutdown();
    }

    scheduler.Shutdown();
    (void)MFShutdown();
    if (comInitialized) CoUninitialize();
    std::filesystem::remove_all(root);
    return audible && stats.mixedFrames == 1024 && unifiedRuntimePassed ? 0 : 5;
}
