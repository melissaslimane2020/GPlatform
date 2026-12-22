#pragma once
#include "GPlatform/Audio/AudioCapture.hpp"
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
namespace GPlatform::Creator
{
    enum class RecordingState { Idle, Starting, Recording, Stopping, Failed };
    enum class VideoEncoderPreference { PreferHardware, HardwareOnly, SoftwareOnly };
    enum class VideoEncoderKind { Unknown, Hardware, Software };
    using AudioCaptureDevice = GPlatform::Audio::AudioCaptureDeviceInfo;
    [[nodiscard]] std::vector<AudioCaptureDevice> EnumerateMicrophoneDevices();
    [[nodiscard]] std::vector<AudioCaptureDevice> EnumerateAudioOutputDevices();
    struct DisplayCaptureDevice
    {
        std::uint32_t adapterIndex = 0;
        std::uint32_t outputIndex = 0;
        std::wstring name;
        std::wstring deviceName;
        std::uint32_t width = 0, height = 0;
    };
    [[nodiscard]] std::vector<DisplayCaptureDevice> EnumerateDisplayCaptureDevices();
    [[nodiscard]] inline bool IsCaptureRegionWithinDisplay(
        std::uint32_t displayWidth, std::uint32_t displayHeight,
        std::int32_t x, std::int32_t y, std::uint32_t width, std::uint32_t height) noexcept
    {
        return displayWidth > 0 && displayHeight > 0 && x >= 0 && y >= 0 &&
            width >= 2 && height >= 2 &&
            static_cast<std::uint64_t>(x) + width <= displayWidth &&
            static_cast<std::uint64_t>(y) + height <= displayHeight;
    }
    struct ScreenRecordingConfig
    {
        std::filesystem::path outputPath;
        std::uint32_t width = 0, height = 0, framesPerSecond = 30, bitrateBitsPerSecond = 12000000;
        int sourceX = 0, sourceY = 0;
        std::uint32_t sourceWidth = 0, sourceHeight = 0;
        std::uint32_t adapterIndex = 0;
        std::uint32_t outputIndex = 0;
        // Optional crop rectangle in coordinates local to the selected DXGI output.
        // A zero width/height pair means capture the complete display.
        std::int32_t regionX = 0, regionY = 0;
        std::uint32_t regionWidth = 0, regionHeight = 0;
        VideoEncoderPreference videoEncoderPreference = VideoEncoderPreference::PreferHardware;
        bool captureSystemAudio = true;
        bool captureMicrophone = true;
        std::wstring microphoneDeviceId;
        std::wstring systemAudioDeviceId;
    };
    struct RecordingStats
    {
        RecordingState state = RecordingState::Idle;
        std::uint64_t framesWritten = 0, droppedFrames = 0;
        std::wstring lastError;
        std::filesystem::path outputPath;
        std::uint32_t width = 0, height = 0, framesPerSecond = 0;
        std::wstring videoEncoderName;
        bool hardwareVideoEncoder = false;
        VideoEncoderKind videoEncoderKind = VideoEncoderKind::Unknown;
        bool systemAudioCaptured = false, microphoneCaptured = false;
        std::uint64_t systemAudioDiscontinuities = 0, microphoneAudioDiscontinuities = 0;
        bool mp4Validated = false;
        std::wstring mp4ValidationSummary;
    };
    // Native Windows primary-display capture encoded to H.264 MP4 through Media Foundation.
    class ScreenRecorder final
    {
    public:
        ScreenRecorder() = default;
        ~ScreenRecorder();
        ScreenRecorder(const ScreenRecorder&) = delete;
        ScreenRecorder& operator=(const ScreenRecorder&) = delete;
        [[nodiscard]] bool Start(const ScreenRecordingConfig& config);
        void Stop() noexcept;
        [[nodiscard]] RecordingStats GetStats() const;
        [[nodiscard]] bool IsRecording() const noexcept;
    private:
        void WorkerMain(ScreenRecordingConfig config) noexcept;
        void SetError(const std::wstring& message) noexcept;
        mutable std::mutex m_mutex;
        std::condition_variable m_startCondition;
        std::thread m_worker;
        std::atomic<bool> m_stopRequested{ false };
        RecordingStats m_stats;
        bool m_startupComplete = false, m_startupSucceeded = false;
    };
}
