#include "GPlatform/Audio/AudioCapture.hpp"

#include <cassert>

int main() {
    using namespace GPlatform::Audio;

    static_assert(CanonicalAudioPcmSampleRate == 48000);
    static_assert(MaxAudioPcmChannels == 8);
    static_assert(AudioPcmFormat{48000, AudioPcmChannelLayout::Mono}.IsCanonical());
    static_assert(AudioPcmFormat{48000, AudioPcmChannelLayout::Stereo}.IsCanonical());
    static_assert(AudioPcmFormat{48000, AudioPcmChannelLayout::Quad}.IsCanonical());
    static_assert(AudioPcmFormat{48000, AudioPcmChannelLayout::Surround51}.IsCanonical());
    static_assert(AudioPcmFormat{48000, AudioPcmChannelLayout::Surround71}.IsCanonical());
    static_assert(AudioPcmFormat{44100, AudioPcmChannelLayout::Stereo}.IsValid());
    static_assert(!AudioPcmFormat{44100, AudioPcmChannelLayout::Stereo}.IsCanonical());
    static_assert(!AudioPcmFormat{48000, AudioPcmChannelLayout::Unknown}.IsValid());
    static_assert(!AudioPcmFormat{192001, AudioPcmChannelLayout::Stereo}.IsValid());
    static_assert(AudioPcmFormat::ChannelCount(AudioPcmChannelLayout::Surround71) == 8);
    static_assert(!AudioPcmFormat::ChannelCountMatches(6, AudioPcmChannelLayout::Surround71));

    AudioCaptureFormat valid{};
    assert(valid.IsValid());
    AudioCaptureFormat invalidLayout{};
    invalidLayout.channels = 6;
    assert(!invalidLayout.IsValid());
    invalidLayout.channelLayout = AudioPcmChannelLayout::Surround51;
    assert(invalidLayout.IsValid());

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
