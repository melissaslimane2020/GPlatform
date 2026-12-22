#pragma once

#include "GPlatform/AudioDSP/AudioPcmFormat.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace GPlatform::Audio {

enum class AudioCaptureSource : std::uint8_t {
    Microphone,
    OutputLoopback
};

struct AudioCaptureDeviceInfo {
    // Opaque, backend-issued identifier. Valid for device selection, not a durable asset ID.
    std::wstring id;
    std::wstring name;
};

struct AudioCaptureFormat {
    std::uint32_t sampleRate = 48000;
    std::uint32_t channels = 2;
    AudioPcmChannelLayout channelLayout = AudioPcmChannelLayout::Stereo;

    [[nodiscard]] bool IsValid() const noexcept {
        return IsSupportedAudioPcmSampleRate(sampleRate) &&
            AudioPcmFormat::ChannelCountMatches(channels, channelLayout);
    }
};

struct AudioCapturePacket {
    // Interleaved float32 PCM. The vector is populated on the caller's control/worker thread,
    // never by a Level 7 real-time callback.
    std::vector<float> samples;
    std::uint32_t frameCount = 0;
    std::uint32_t sampleRate = 0;
    std::uint32_t channels = 0;
    AudioPcmChannelLayout channelLayout = AudioPcmChannelLayout::Unknown;
    std::uint64_t devicePositionFrames = 0;
    // Monotonic WASAPI QPC timestamp in 100-nanosecond units when available.
    std::uint64_t qpcPosition100ns = 0;
    bool silent = false;
    bool discontinuity = false;
    bool timestampValid = true;
};

enum class AudioCaptureReadResult : std::uint8_t {
    Data,
    NoData,
    Error
};

struct AudioCaptureError {
    std::int32_t nativeCode = 0;
    std::wstring message;
    [[nodiscard]] bool HasError() const noexcept { return nativeCode != 0 || !message.empty(); }
};

// Enumerations are performed by Level 7. The returned identifiers are opaque backend tokens;
// consumers must not parse them or use them as persistent asset/project identity.
[[nodiscard]] std::vector<AudioCaptureDeviceInfo> EnumerateMicrophoneDevices();
[[nodiscard]] std::vector<AudioCaptureDeviceInfo> EnumerateAudioOutputDevices();

// Owns one native audio capture stream. The current native provider is Windows/WASAPI; other
// platforms report an unsupported-backend error. Start, Read, Stop and destruction must occur
// on the same thread. Read is a non-blocking poll intended for a non-real-time capture worker.
// It returns timestamped PCM packets (maximum 65,536 frames per packet); it never writes a media container or performs muxing.
//
// Privacy contract: Start opens the native stream immediately; it does not show a consent dialog
// or request cross-platform microphone authorization. Callers must first complete the platform's
// user-initiated permission flow and must not expose Start while permission is denied, restricted,
// unknown, or unsupported. Re-check OS authorization before every new session, stop promptly on
// revocation/interruption, and provide a visible in-app capture indicator and stop control. Device
// enumeration must not request permission or activate the microphone. See
// DOC/MICROPHONE_PERMISSION_AND_PRIVACY.md for the normative per-platform policy.
class AudioCaptureStream final {
public:
    AudioCaptureStream();
    ~AudioCaptureStream();

    AudioCaptureStream(const AudioCaptureStream&) = delete;
    AudioCaptureStream& operator=(const AudioCaptureStream&) = delete;
    AudioCaptureStream(AudioCaptureStream&&) = delete;
    AudioCaptureStream& operator=(AudioCaptureStream&&) = delete;

    [[nodiscard]] bool Start(
        AudioCaptureSource source,
        const std::wstring& deviceId,
        AudioCaptureFormat format = {},
        AudioCaptureError* error = nullptr) noexcept;

    [[nodiscard]] AudioCaptureReadResult Read(
        AudioCapturePacket& packet,
        AudioCaptureError* error = nullptr) noexcept;

    void Stop() noexcept;
    [[nodiscard]] bool IsRunning() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace GPlatform::Audio
