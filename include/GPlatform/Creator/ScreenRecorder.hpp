#pragma once
#include <Windows.h>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <algorithm>
#include <limits>
#include <string>
#include <thread>
#include <vector>
namespace GPlatform::Creator
{
    enum class RecordingState { Idle, Starting, Recording, Stopping, Failed };
    enum class VideoEncoderPreference { PreferHardware, HardwareOnly, SoftwareOnly };
    enum class VideoEncoderKind { Unknown, Hardware, Software };
    inline constexpr std::uint64_t RecordingTimeUnitsPerSecond = 10'000'000ULL;
    struct VideoFrameTiming
    {
        std::uint64_t sampleTime100ns = 0;
        std::uint64_t sampleDuration100ns = 0;
        std::uint64_t missedFrameIntervals = 0;
    };
    // Derive video PTS from the same monotonic QPC/100-ns timeline used by WASAPI.
    // framesWritten includes the frame currently being timestamped.
    [[nodiscard]] inline bool TryCalculateVideoFrameTiming(
        std::uint64_t qpcNow100ns, std::uint64_t sessionStart100ns,
        std::uint32_t framesPerSecond, std::uint64_t previousSampleEnd100ns,
        std::uint64_t framesWritten, VideoFrameTiming& timing) noexcept
    {
        if (framesPerSecond == 0 || framesWritten == 0 || qpcNow100ns < sessionStart100ns)
            return false;
        const std::uint64_t duration = RecordingTimeUnitsPerSecond / framesPerSecond;
        if (duration == 0) return false;
        const std::uint64_t elapsed = qpcNow100ns - sessionStart100ns;
        const std::uint64_t sampleTime = (std::max)(elapsed, previousSampleEnd100ns);
        const std::uint64_t wholeSeconds = sampleTime / RecordingTimeUnitsPerSecond;
        const std::uint64_t remainder = sampleTime % RecordingTimeUnitsPerSecond;
        const std::uint64_t fractionalIntervals =
            (remainder * framesPerSecond) / RecordingTimeUnitsPerSecond;
        if (wholeSeconds > ((std::numeric_limits<std::uint64_t>::max)() - fractionalIntervals) /
            framesPerSecond)
            return false;
        const std::uint64_t elapsedIntervals = wholeSeconds * framesPerSecond + fractionalIntervals;
        timing.sampleTime100ns = sampleTime;
        timing.sampleDuration100ns = duration;
        timing.missedFrameIntervals = elapsedIntervals > framesWritten
            ? elapsedIntervals - framesWritten : 0;
        return true;
    }
    struct AudioCaptureDevice
    {
        std::wstring id;
        std::wstring name;
    };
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
