#include "GPlatform/Audio/AudioCapture.hpp"

#include <cassert>

int main() {
    using namespace GPlatform::Audio;

    AudioCaptureFormat valid{};
    assert(valid.IsValid());

    AudioCaptureFormat invalidRate{};
    invalidRate.sampleRate = 0;
    assert(!invalidRate.IsValid());

    AudioCaptureFormat invalidChannels{};
    invalidChannels.channels = 0;
    assert(!invalidChannels.IsValid());

    AudioCaptureStream stream;
    assert(!stream.IsRunning());

    AudioCaptureError error{};
    assert(!stream.Start(AudioCaptureSource::Microphone, {}, invalidRate, &error));
    assert(error.HasError());
    assert(!stream.IsRunning());

    error = {};
    AudioCapturePacket packet{};
    assert(stream.Read(packet, &error) == AudioCaptureReadResult::Error);
    assert(error.HasError());

    stream.Stop();
    stream.Stop();
    assert(!stream.IsRunning());

    return 0;
}
