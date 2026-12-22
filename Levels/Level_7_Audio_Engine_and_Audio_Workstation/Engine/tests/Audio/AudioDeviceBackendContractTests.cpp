#include "GPlatform/Audio/IAudioDeviceBackend.hpp"

#include <cassert>
#include <string_view>

namespace {
using namespace GPlatform::Audio;

void Process(const AudioDeviceProcessBuffer&, void*) noexcept {}

class FakeAudioDeviceBackend final : public IAudioDeviceBackend {
public:
    std::string_view GetBackendName() const noexcept override { return "test-fake"; }

    bool EnumerateDevices(
        AudioDeviceDirection direction,
        std::vector<AudioDeviceDescriptor>& devices,
        AudioDeviceBackendError& error) override {
        error.Clear();
        devices.clear();
        devices.push_back({"fake-default", "Fake default device", direction, true});
        return true;
    }

    bool Open(
        std::string_view deviceId,
        AudioDeviceDirection direction,
        const AudioDeviceStreamFormat& requestedFormat,
        AudioDeviceProcessCallback callback,
        void* userData,
        AudioDeviceStreamFormat& negotiatedFormat,
        AudioDeviceBackendError& error) override {
        error.Clear();
        if (open_ || !requestedFormat.IsValid() || callback == nullptr ||
            (!deviceId.empty() && deviceId != "fake-default")) {
            error.code = 1;
            error.message = "Invalid or unavailable fake device request.";
            return false;
        }
        direction_ = direction;
        callback_ = callback;
        userData_ = userData;
        negotiatedFormat = requestedFormat;
        format_ = requestedFormat;
        open_ = true;
        return true;
    }

    bool Start(AudioDeviceBackendError& error) override {
        error.Clear();
        if (!open_) {
            error.code = 2;
            error.message = "Device is not open.";
            return false;
        }
        running_ = true;
        return true;
    }

    void Stop() noexcept override { running_ = false; }
    void Close() noexcept override {
        running_ = false;
        open_ = false;
        callback_ = nullptr;
        userData_ = nullptr;
    }
    bool IsOpen() const noexcept override { return open_; }
    bool IsRunning() const noexcept override { return running_; }
    AudioDeviceStreamFormat GetNegotiatedFormat() const noexcept override { return format_; }

private:
    AudioDeviceDirection direction_ = AudioDeviceDirection::Output;
    AudioDeviceProcessCallback callback_ = nullptr;
    void* userData_ = nullptr;
    AudioDeviceStreamFormat format_{};
    bool open_ = false;
    bool running_ = false;
};
} // namespace

int main() {
    using namespace GPlatform::Audio;

    static_assert(AudioDeviceStreamFormat{}.IsValid());
    static_assert(!AudioDeviceStreamFormat{0, 2, 256}.IsValid());
    static_assert(!AudioDeviceStreamFormat{48000, 0, 256}.IsValid());
    static_assert(!AudioDeviceStreamFormat{48000, 2, 0}.IsValid());

    FakeAudioDeviceBackend backend;
    assert(backend.GetBackendName() == "test-fake");
    assert(!backend.IsOpen());
    assert(!backend.IsRunning());

    AudioDeviceBackendError error{};
    assert(!backend.Start(error));
    assert(error.HasError());

    std::vector<AudioDeviceDescriptor> devices;
    assert(backend.EnumerateDevices(AudioDeviceDirection::Output, devices, error));
    assert(!error.HasError());
    assert(devices.size() == 1);
    assert(devices.front().id == "fake-default");
    assert(devices.front().isDefault);

    AudioDeviceStreamFormat negotiated{};
    AudioDeviceStreamFormat invalid{};
    invalid.sampleRate = 0;
    assert(!backend.Open({}, AudioDeviceDirection::Output, invalid,
        &Process, nullptr, negotiated, error));
    assert(error.HasError());
    assert(!backend.IsOpen());

    AudioDeviceStreamFormat requested{44100, 2, 128};
    assert(backend.Open({}, AudioDeviceDirection::Output, requested,
        &Process, nullptr, negotiated, error));
    assert(!error.HasError());
    assert(backend.IsOpen());
    assert(!backend.IsRunning());
    assert(negotiated.sampleRate == 44100);
    assert(backend.GetNegotiatedFormat().periodFrames == 128);

    assert(backend.Start(error));
    assert(backend.IsRunning());
    backend.Stop();
    assert(backend.IsOpen());
    assert(!backend.IsRunning());
    backend.Close();
    backend.Close();
    assert(!backend.IsOpen());
    assert(!backend.IsRunning());
    return 0;
}
