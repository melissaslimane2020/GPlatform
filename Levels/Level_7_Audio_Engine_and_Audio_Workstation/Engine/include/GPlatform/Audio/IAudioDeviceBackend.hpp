#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace GPlatform::Audio {

// Platform-neutral device direction. A backend maps these values to its native API.
enum class AudioDeviceDirection : std::uint8_t {
    Input,
    Output,
    Duplex
};

// Device identifiers are opaque, backend-issued tokens. They are valid only for
// the lifetime/scope documented by the backend and are not project asset IDs.
struct AudioDeviceDescriptor {
    std::string id;
    std::string name;
    AudioDeviceDirection direction = AudioDeviceDirection::Output;
    bool isDefault = false;
};

// Float32 interleaved stream format shared by all implementations of this contract.
struct AudioDeviceStreamFormat {
    std::uint32_t sampleRate = 48000;
    std::uint32_t channels = 2;
    std::uint32_t periodFrames = 256;

    [[nodiscard]] constexpr bool IsValid() const noexcept {
        return sampleRate >= 8000 && sampleRate <= 192000 &&
            channels >= 1 && channels <= 8 &&
            periodFrames >= 1 && periodFrames <= 8192;
    }
};

struct AudioDeviceBackendError {
    // Backend-local diagnostic code. It is opaque and must not be interpreted as
    // an operating-system or third-party SDK constant by callers.
    std::int32_t code = 0;
    std::string message;

    [[nodiscard]] bool HasError() const noexcept {
        return code != 0 || !message.empty();
    }

    void Clear() noexcept {
        code = 0;
        message.clear();
    }
};

// One callback buffer. Input/output pointers are null when that direction is not
// part of the opened stream. Samples are interleaved float32 and contain
// frameCount * channels values when the corresponding pointer is non-null.
struct AudioDeviceProcessBuffer {
    const float* input = nullptr;
    float* output = nullptr;
    std::uint32_t frameCount = 0;
    std::uint32_t sampleRate = 0;
    std::uint32_t channels = 0;
};

// The callback runs on the backend's real-time audio thread. It must not block,
// allocate, perform I/O, throw, or call lifecycle/control methods on the backend.
using AudioDeviceProcessCallback =
    void (*)(const AudioDeviceProcessBuffer& buffer, void* userData) noexcept;

// Level 7's device boundary. Implementations own all native device/API objects;
// no operating-system, driver, SDK, or third-party backend type may cross this
// interface. Implementations must document their device-ID lifetime and callback
// threading behavior.
//
// Lifecycle methods (EnumerateDevices/Open/Start/Stop/Close) are control-plane
// operations and must be called from one owning control thread per instance.
// Open negotiates a format but does not start callbacks. Close is idempotent.
// Stop is safe when already stopped. Destruction must release any remaining
// native resources without invoking the process callback again.
class IAudioDeviceBackend {
public:
    virtual ~IAudioDeviceBackend() = default;

    [[nodiscard]] virtual std::string_view GetBackendName() const noexcept = 0;

    [[nodiscard]] virtual bool EnumerateDevices(
        AudioDeviceDirection direction,
        std::vector<AudioDeviceDescriptor>& devices,
        AudioDeviceBackendError& error) = 0;

    // An empty deviceId requests the backend's default device for the direction.
    // requestedFormat must be valid. On success, negotiatedFormat returns the
    // actual stream format and the callback/userData pair is retained until Close.
    [[nodiscard]] virtual bool Open(
        std::string_view deviceId,
        AudioDeviceDirection direction,
        const AudioDeviceStreamFormat& requestedFormat,
        AudioDeviceProcessCallback callback,
        void* userData,
        AudioDeviceStreamFormat& negotiatedFormat,
        AudioDeviceBackendError& error) = 0;

    [[nodiscard]] virtual bool Start(AudioDeviceBackendError& error) = 0;
    virtual void Stop() noexcept = 0;
    virtual void Close() noexcept = 0;

    [[nodiscard]] virtual bool IsOpen() const noexcept = 0;
    [[nodiscard]] virtual bool IsRunning() const noexcept = 0;
    [[nodiscard]] virtual AudioDeviceStreamFormat GetNegotiatedFormat() const noexcept = 0;
};

} // namespace GPlatform::Audio
