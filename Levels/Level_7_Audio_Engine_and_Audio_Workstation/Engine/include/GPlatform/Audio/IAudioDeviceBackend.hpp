#pragma once

#include "GPlatform/AudioDSP/AudioPcmFormat.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace GPlatform::Audio {

enum class AudioDeviceDirection : std::uint8_t { Input, Output, Duplex };

struct AudioDeviceDescriptor {
    std::string id;
    std::string name;
    AudioDeviceDirection direction = AudioDeviceDirection::Output;
    bool isDefault = false;
};

struct AudioDeviceStreamFormat {
    std::uint32_t sampleRate = 48000;
    std::uint32_t channels = 2;
    std::uint32_t periodFrames = 256;
    AudioPcmChannelLayout channelLayout = AudioPcmChannelLayout::Stereo;

    [[nodiscard]] constexpr bool IsValid() const noexcept {
        std::size_t samples = 0, bytes = 0;
        return channels == AudioPcmFormat::ChannelCount(channelLayout) &&
            TryGetAudioPcmBufferSize(
                AudioPcmFormat{sampleRate, channelLayout}, periodFrames, samples, bytes) &&
            periodFrames <= 8192;
    }
};

struct AudioDeviceBackendError {
    std::int32_t code = 0;
    std::string message;

    [[nodiscard]] bool HasError() const noexcept { return code != 0 || !message.empty(); }
    void Clear() noexcept { code = 0; message.clear(); }
};

struct AudioDeviceProcessBuffer {
    const float* input = nullptr;
    float* output = nullptr;
    std::uint32_t frameCount = 0;
    std::uint32_t sampleRate = 0;
    std::uint32_t channels = 0;
    AudioPcmChannelLayout channelLayout = AudioPcmChannelLayout::Unknown;

    [[nodiscard]] bool IsValid() const noexcept {
        std::size_t samples = 0, bytes = 0;
        return (input != nullptr || output != nullptr) &&
            channels == AudioPcmFormat::ChannelCount(channelLayout) &&
            TryGetAudioPcmBufferSize(
                AudioPcmFormat{sampleRate, channelLayout}, frameCount, samples, bytes);
    }
};

// Invoked on the native real-time process thread. Implementations must be
// allocation-free, lock-free, non-blocking, I/O-free, log-free, and bounded.
// The noexcept type prevents exception propagation across the backend ABI;
// throwing from an implementation still terminates the process.
using AudioDeviceProcessCallback =
    void (*)(const AudioDeviceProcessBuffer& buffer, void* userData) noexcept;

// Invoked by the backend notification path. It is a signal-only callback:
// publish an atomic event/request and return; never perform device lifecycle work.

enum class AudioDeviceEventType : std::uint8_t {
    Started,
    Stopped,
    Disconnected,
    Reconnected,
    InterruptionBegan,
    InterruptionEnded,
    FormatChanged,
    BackendError
};

struct AudioDeviceEvent {
    AudioDeviceEventType type = AudioDeviceEventType::BackendError;
    std::int32_t backendCode = 0;
};

using AudioDeviceEventCallback =
    void (*)(const AudioDeviceEvent& event, void* userData) noexcept;

// Monotonic stream clock snapshot. framePosition is relative to the current stream
// generation; hostTimeNanoseconds uses the backend's monotonic host timebase.
// latencyFrames is the best available output/capture latency estimate, or zero
// when the backend cannot provide one. A snapshot is valid only when valid=true.
struct AudioDeviceClockSnapshot {
    std::uint64_t framePosition = 0;
    std::uint64_t hostTimeNanoseconds = 0;
    std::uint32_t latencyFrames = 0;
    std::uint32_t sampleRate = 0;
    std::uint64_t streamGeneration = 0;
    bool valid = false;
};

// Platform-neutral boundary. Native handles, SDK types and third-party backend
// types remain private to concrete Level 7 implementations.
//
// Control-plane methods (enumeration, open, configure, callback registration,
// start/stop/close) are serialized by one owning control thread per instance.
// The process callback is real-time: no blocking, allocation, I/O, exceptions,
// logging, discovery, or lifecycle calls. Event callbacks are notification-only;
// they must enqueue work for the recovery/control thread and never reopen devices.
class IAudioDeviceBackend {
public:
    virtual ~IAudioDeviceBackend() = default;

    [[nodiscard]] virtual std::string_view GetBackendName() const noexcept = 0;

    // Discovery has no side effects on the active stream and never opens a device.
    [[nodiscard]] virtual bool EnumerateDevices(
        AudioDeviceDirection direction,
        std::vector<AudioDeviceDescriptor>& devices,
        AudioDeviceBackendError& error) = 0;

    // Open acquires the selected native endpoint only. An empty ID selects the
    // platform default. It must not configure or start a stream.
    [[nodiscard]] virtual bool Open(
        std::string_view deviceId,
        AudioDeviceDirection direction,
        AudioDeviceBackendError& error) = 0;

    // Stream negotiation is an explicit phase after Open and before callback setup.
    [[nodiscard]] virtual bool ConfigureStream(
        const AudioDeviceStreamFormat& requestedFormat,
        AudioDeviceStreamFormat& negotiatedFormat,
        AudioDeviceBackendError& error) = 0;

    // Callback delivery is independently registered after stream configuration.
    // A null callback detaches delivery and is only valid while stopped.
    [[nodiscard]] virtual bool SetProcessCallback(
        AudioDeviceProcessCallback callback,
        void* userData,
        AudioDeviceBackendError& error) = 0;

    // Device events are control notifications, not audio data callbacks.
    // A null callback detaches notifications.
    [[nodiscard]] virtual bool SetEventCallback(
        AudioDeviceEventCallback callback,
        void* userData,
        AudioDeviceBackendError& error) = 0;

    [[nodiscard]] virtual bool Start(AudioDeviceBackendError& error) = 0;
    virtual void Stop() noexcept = 0;
    virtual void Close() noexcept = 0;

    [[nodiscard]] virtual bool IsOpen() const noexcept = 0;
    [[nodiscard]] virtual bool IsConfigured() const noexcept = 0;
    [[nodiscard]] virtual bool IsRunning() const noexcept = 0;
    [[nodiscard]] virtual AudioDeviceStreamFormat GetNegotiatedFormat() const noexcept = 0;
    [[nodiscard]] virtual AudioDeviceClockSnapshot GetClockSnapshot() const noexcept = 0;
};

} // namespace GPlatform::Audio
