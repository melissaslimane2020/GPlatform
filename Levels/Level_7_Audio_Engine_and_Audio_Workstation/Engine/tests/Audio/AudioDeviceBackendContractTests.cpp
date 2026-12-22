#include "GPlatform/Audio/IAudioDeviceBackend.hpp"

#include <cassert>
#include <string_view>

namespace {
using namespace GPlatform::Audio;

void Process(const AudioDeviceProcessBuffer&, void* userData) noexcept {
    if (userData) ++*static_cast<unsigned*>(userData);
}
void OnEvent(const AudioDeviceEvent& event, void* userData) noexcept {
    if (userData) *static_cast<AudioDeviceEventType*>(userData) = event.type;
}

class FakeAudioDeviceBackend final : public IAudioDeviceBackend {
public:
    std::string_view GetBackendName() const noexcept override { return "test-fake"; }

    bool EnumerateDevices(AudioDeviceDirection direction,
        std::vector<AudioDeviceDescriptor>& devices, AudioDeviceBackendError& error) override {
        error.Clear();
        devices.clear();
        devices.push_back({"fake-default", "Fake default device", direction, true});
        return true;
    }

    bool Open(std::string_view deviceId, AudioDeviceDirection direction,
        AudioDeviceBackendError& error) override {
        error.Clear();
        if (open_ || (!deviceId.empty() && deviceId != "fake-default")) {
            error.code = 1;
            error.message = "Invalid or unavailable fake device request.";
            return false;
        }
        direction_ = direction;
        open_ = true;
        return true;
    }

    bool ConfigureStream(const AudioDeviceStreamFormat& requested,
        AudioDeviceStreamFormat& negotiated, AudioDeviceBackendError& error) override {
        error.Clear();
        if (!open_ || configured_ || running_ || !requested.IsValid()) {
            error.code = 2;
            error.message = "Stream configuration requires an open, unconfigured device and a valid format.";
            return false;
        }
        format_ = requested;
        negotiated = format_;
        configured_ = true;
        return true;
    }

    bool SetProcessCallback(AudioDeviceProcessCallback callback, void* userData,
        AudioDeviceBackendError& error) override {
        error.Clear();
        if (!configured_ || running_) {
            error.code = 3;
            error.message = "Process callback can only be changed on a configured stopped stream.";
            return false;
        }
        processCallback_ = callback;
        processUserData_ = userData;
        return true;
    }

    bool SetEventCallback(AudioDeviceEventCallback callback, void* userData,
        AudioDeviceBackendError& error) override {
        error.Clear();
        if (running_) {
            error.code = 4;
            error.message = "Event callback cannot be changed while running.";
            return false;
        }
        eventCallback_ = callback;
        eventUserData_ = userData;
        return true;
    }

    bool Start(AudioDeviceBackendError& error) override {
        error.Clear();
        if (!open_ || !configured_ || processCallback_ == nullptr || running_) {
            error.code = 5;
            error.message = "Start requires an open, configured stream with a process callback.";
            return false;
        }
        running_ = true;
        clock_ = {128, 1'000'000, 64, format_.sampleRate, generation_, true};
        if (eventCallback_) eventCallback_({AudioDeviceEventType::Started, 0}, eventUserData_);
        return true;
    }

    void Stop() noexcept override {
        if (!running_) return;
        running_ = false;
        clock_.valid = false;
        if (eventCallback_) eventCallback_({AudioDeviceEventType::Stopped, 0}, eventUserData_);
    }

    void Close() noexcept override {
        Stop();
        processCallback_ = nullptr;
        processUserData_ = nullptr;
        eventCallback_ = nullptr;
        eventUserData_ = nullptr;
        configured_ = false;
        open_ = false;
        ++generation_;
    }

    bool IsOpen() const noexcept override { return open_; }
    bool IsConfigured() const noexcept override { return configured_; }
    bool IsRunning() const noexcept override { return running_; }
    AudioDeviceStreamFormat GetNegotiatedFormat() const noexcept override { return format_; }
    AudioDeviceClockSnapshot GetClockSnapshot() const noexcept override { return clock_; }

    void DeliverForTest() noexcept {
        if (!running_ || !processCallback_) return;
        const AudioDeviceProcessBuffer buffer{nullptr, nullptr, format_.periodFrames,
            format_.sampleRate, format_.channels, format_.channelLayout};
        processCallback_(buffer, processUserData_);
        clock_.framePosition += format_.periodFrames;
    }

private:
    AudioDeviceDirection direction_ = AudioDeviceDirection::Output;
    AudioDeviceProcessCallback processCallback_ = nullptr;
    void* processUserData_ = nullptr;
    AudioDeviceEventCallback eventCallback_ = nullptr;
    void* eventUserData_ = nullptr;
    AudioDeviceStreamFormat format_{};
    AudioDeviceClockSnapshot clock_{};
    std::uint64_t generation_ = 1;
    bool open_ = false;
    bool configured_ = false;
    bool running_ = false;
};
} // namespace

int main() {
    using namespace GPlatform::Audio;

    static_assert(AudioDeviceStreamFormat{}.IsValid());
    static_assert(!AudioDeviceStreamFormat{48000, 6, 256}.IsValid());
    static_assert(AudioDeviceStreamFormat{48000, 6, 256,
        AudioPcmChannelLayout::Surround51}.IsValid());
    static_assert(!AudioDeviceStreamFormat{0, 2, 256}.IsValid());
    static_assert(!AudioDeviceStreamFormat{48000, 0, 256}.IsValid());
    static_assert(!AudioDeviceStreamFormat{48000, 2, 0}.IsValid());

    FakeAudioDeviceBackend backend;
    assert(backend.GetBackendName() == "test-fake");
    assert(!backend.IsOpen() && !backend.IsConfigured() && !backend.IsRunning());

    AudioDeviceBackendError error{};
    assert(!backend.Start(error));
    assert(error.HasError());

    // Discovery is independent: it must not acquire or configure a device.
    std::vector<AudioDeviceDescriptor> devices;
    assert(backend.EnumerateDevices(AudioDeviceDirection::Output, devices, error));
    assert(!error.HasError() && devices.size() == 1);
    assert(devices.front().id == "fake-default" && devices.front().isDefault);
    assert(!backend.IsOpen() && !backend.IsConfigured());

    assert(!backend.Open("missing-device", AudioDeviceDirection::Output, error));
    assert(error.HasError() && !backend.IsOpen());
    assert(backend.Open({}, AudioDeviceDirection::Output, error));
    assert(!error.HasError() && backend.IsOpen());
    assert(!backend.IsConfigured() && !backend.IsRunning());

    AudioDeviceStreamFormat negotiated{};
    AudioDeviceStreamFormat invalid{0, 2, 256};
    assert(!backend.ConfigureStream(invalid, negotiated, error));
    assert(error.HasError() && !backend.IsConfigured());

    AudioDeviceStreamFormat requested{44100, 2, 128};
    assert(backend.ConfigureStream(requested, negotiated, error));
    assert(!error.HasError() && backend.IsConfigured());
    assert(negotiated.sampleRate == 44100 && negotiated.periodFrames == 128);

    // Callback registration is its own phase and Start cannot skip it.
    assert(!backend.Start(error));
    assert(error.HasError());
    unsigned callbackCount = 0;
    AudioDeviceEventType lastEvent = AudioDeviceEventType::BackendError;
    assert(backend.SetProcessCallback(&Process, &callbackCount, error));
    assert(backend.SetEventCallback(&OnEvent, &lastEvent, error));
    assert(backend.Start(error));
    assert(backend.IsRunning() && lastEvent == AudioDeviceEventType::Started);

    const auto before = backend.GetClockSnapshot();
    assert(before.valid && before.sampleRate == 44100 && before.framePosition == 128);
    backend.DeliverForTest();
    assert(callbackCount == 1);
    const auto after = backend.GetClockSnapshot();
    assert(after.valid && after.framePosition == 256);
    assert(after.streamGeneration == before.streamGeneration);

    float processSample = 0.0f;
    const AudioDeviceProcessBuffer validBlock{nullptr, &processSample, 256,
        48000, 2, AudioPcmChannelLayout::Stereo};
    assert(validBlock.IsValid());
    const AudioDeviceProcessBuffer missingStorage{nullptr, nullptr, 256,
        48000, 2, AudioPcmChannelLayout::Stereo};
    assert(!missingStorage.IsValid());
    const AudioDeviceProcessBuffer mismatchedMap{nullptr, &processSample, 256,
        48000, 6, AudioPcmChannelLayout::Stereo};
    assert(!mismatchedMap.IsValid());
    const AudioDeviceProcessBuffer oversizedBlock{nullptr, &processSample,
        static_cast<std::uint32_t>(MaxAudioPcmBufferFrames + 1),
        48000, 2, AudioPcmChannelLayout::Stereo};
    assert(!oversizedBlock.IsValid());

    backend.Stop();
    assert(backend.IsOpen() && backend.IsConfigured() && !backend.IsRunning());
    assert(!backend.GetClockSnapshot().valid);
    assert(lastEvent == AudioDeviceEventType::Stopped);

    // A stopped configured stream may replace/detach its callback before restart.
    assert(backend.SetProcessCallback(nullptr, nullptr, error));
    assert(!backend.Start(error));
    assert(error.HasError());
    backend.Close();
    backend.Close();
    assert(!backend.IsOpen() && !backend.IsConfigured() && !backend.IsRunning());
    assert(!backend.GetClockSnapshot().valid);
    return 0;
}
