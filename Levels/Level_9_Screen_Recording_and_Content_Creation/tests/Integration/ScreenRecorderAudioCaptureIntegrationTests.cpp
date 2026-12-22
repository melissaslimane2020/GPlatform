#include "GPlatform/Creator/ScreenRecorder.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>

int main() {
    const char* optIn = std::getenv("GPLATFORM_RUN_HARDWARE_AUDIO_INTEGRATION_TESTS");
    if (!optIn || std::string(optIn) != "1")
        return 77; // Hardware integration is explicitly opt-in.

    const auto displays = GPlatform::Creator::EnumerateDisplayCaptureDevices();
    const auto microphones = GPlatform::Creator::EnumerateMicrophoneDevices();
    const auto outputs = GPlatform::Creator::EnumerateAudioOutputDevices();
    if (displays.empty() || (microphones.empty() && outputs.empty()))
        return 77; // No usable desktop/audio capture hardware in this session.

    const auto& display = displays.front();
    GPlatform::Creator::ScreenRecordingConfig config{};
    config.adapterIndex = display.adapterIndex;
    config.outputIndex = display.outputIndex;
    config.sourceWidth = display.width;
    config.sourceHeight = display.height;
    config.regionX = 0;
    config.regionY = 0;
    config.regionWidth = display.width > 1280 ? 1280u : display.width;
    config.regionHeight = display.height > 720 ? 720u : display.height;
    config.framesPerSecond = 15;
    config.captureSystemAudio = !outputs.empty();
    config.captureMicrophone = !microphones.empty();
    if (config.captureSystemAudio)
        config.systemAudioDeviceId = outputs.front().id;
    if (config.captureMicrophone)
        config.microphoneDeviceId = microphones.front().id;

    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    config.outputPath = std::filesystem::temp_directory_path() /
        (L"gplatform_screenrec_audio_" + std::to_wstring(stamp) + L".mp4");

    GPlatform::Creator::ScreenRecorder recorder;
    if (!recorder.Start(config))
        return 1;

    std::this_thread::sleep_for(std::chrono::seconds(2));
    recorder.Stop();

    const auto stats = recorder.GetStats();
    std::error_code removeError;
    std::filesystem::remove(config.outputPath, removeError);

    if (!stats.mp4Validated || stats.framesWritten == 0)
        return 2;
    if (stats.systemAudioCaptured != config.captureSystemAudio)
        return 3;
    if (stats.microphoneCaptured != config.captureMicrophone)
        return 4;
    return 0;
}
