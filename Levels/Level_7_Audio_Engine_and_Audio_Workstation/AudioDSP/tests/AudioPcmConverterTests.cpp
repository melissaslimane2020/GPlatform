#include "GPlatform/AudioDSP/AudioPcmConverter.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

using namespace GPlatform::Audio;

namespace {
constexpr double Pi = 3.14159265358979323846;

double Rms(const std::vector<float>& samples, std::size_t begin = 0) {
    double sum = 0.0;
    std::size_t count = 0;
    for (std::size_t i = begin; i < samples.size(); ++i) {
        sum += static_cast<double>(samples[i]) * samples[i];
        ++count;
    }
    return count == 0 ? 0.0 : std::sqrt(sum / static_cast<double>(count));
}

std::vector<float> MakeTone(std::uint32_t rate, std::size_t frames, double frequency) {
    std::vector<float> result(frames * 2);
    for (std::size_t i = 0; i < frames; ++i) {
        const float sample = static_cast<float>(0.5 * std::sin(
            2.0 * Pi * frequency * static_cast<double>(i) / rate));
        result[i * 2] = sample;
        result[i * 2 + 1] = sample;
    }
    return result;
}
}

int main() {
    const AudioPcmFormat source48{48000, AudioPcmChannelLayout::Stereo};
    const AudioPcmFormat destination44{44100, AudioPcmChannelLayout::Stereo};
    AudioPcmConverter downsample(source48, destination44);
    assert(downsample.IsValid());
    assert(downsample.RequiredDestinationFrames(48000) == 44100);

    // Passband preservation: 1 kHz should retain its level within a small tolerance.
    const auto passband = MakeTone(48000, 48000, 1000.0);
    std::vector<float> passbandOut(downsample.RequiredDestinationFrames(48000) * 2);
    std::size_t outputFrames = 0;
    assert(downsample.Convert(passband, 48000, passbandOut, outputFrames));
    assert(outputFrames == 44100);
    std::vector<float> passbandLeft;
    passbandLeft.reserve(outputFrames - 256);
    for (std::size_t i = 128; i < outputFrames - 128; ++i)
        passbandLeft.push_back(passbandOut[i * 2]);
    const double passbandGain = Rms(passbandLeft) / Rms(passband);
    assert(passbandGain > 0.97 && passbandGain < 1.03);

    // Anti-alias rejection: 23.9 kHz is above the 22.05 kHz destination Nyquist and close to the source Nyquist; it must be strongly reduced.
    const auto stopband = MakeTone(48000, 48000, 23900.0);
    std::vector<float> stopbandOut(downsample.RequiredDestinationFrames(48000) * 2);
    assert(downsample.Convert(stopband, 48000, stopbandOut, outputFrames));
    std::vector<float> stopbandLeft;
    stopbandLeft.reserve(outputFrames - 256);
    for (std::size_t i = 128; i < outputFrames - 128; ++i)
        stopbandLeft.push_back(stopbandOut[i * 2]);
    const double stopbandRatio = Rms(stopbandLeft) / Rms(stopband);
    assert(stopbandRatio < 0.03);

    // Upsampling preserves DC and computes the exact rounded-up frame budget.
    AudioPcmConverter upsample(destination44, source48);
    assert(upsample.IsValid());
    assert(upsample.RequiredDestinationFrames(441) == 480);
    std::array<float, 882> dc{};
    dc.fill(0.25f);
    std::array<float, 960> dcOut{};
    assert(upsample.Convert(dc, 441, dcOut, outputFrames));
    assert(outputFrames == 480);
    for (std::size_t i = 64; i < outputFrames - 64; ++i) {
        assert(std::abs(dcOut[i * 2] - 0.25f) < 0.002f);
        assert(std::abs(dcOut[i * 2 + 1] - 0.25f) < 0.002f);
    }

    // Explicit channel downmix: center and surrounds are folded with defined
    // coefficients, LFE is intentionally excluded from full-range outputs.
    AudioPcmConverter surroundToStereo(
        AudioPcmFormat{48000, AudioPcmChannelLayout::Surround51}, source48);
    assert(surroundToStereo.IsValid());
    std::array<float, 6> surroundFrame{0.2f, 0.4f, 0.6f, 1.0f, 0.8f, 1.0f};
    std::array<float, 2> stereoFrame{};
    assert(surroundToStereo.Convert(surroundFrame, 1, stereoFrame, outputFrames));
    assert(outputFrames == 1);
    assert(std::abs(stereoFrame[0] - (0.2f + 0.6f * 0.70710678f + 0.8f * 0.70710678f)) < 0.002f);
    assert(std::abs(stereoFrame[1] - (0.4f + 0.6f * 0.70710678f + 1.0f * 0.70710678f)) < 0.002f);

    // Mono to stereo uses center-to-left/right -3 dB mapping.
    AudioPcmConverter monoToStereo(
        AudioPcmFormat{48000, AudioPcmChannelLayout::Mono}, source48);
    std::array<float, 1> mono{0.5f};
    std::array<float, 2> duplicated{};
    assert(monoToStereo.Convert(mono, 1, duplicated, outputFrames));
    assert(std::abs(duplicated[0] - 0.35355339f) < 0.002f);
    assert(std::abs(duplicated[1] - duplicated[0]) < 0.0001f);

    // Native integer conversion clamps, handles NaN, and round-trips safely.
    std::int16_t signed16 = 0;
    AudioPcmConverter::EncodeSample(2.0f, &signed16, AudioPcmNativeSampleType::Signed16);
    assert(signed16 == 32767);
    assert(AudioPcmConverter::DecodeSample(&signed16, AudioPcmNativeSampleType::Signed16) == 32767.0f / 32768.0f);
    AudioPcmConverter::EncodeSample(-1.0f, &signed16, AudioPcmNativeSampleType::Signed16);
    assert(signed16 == (-32768));
    std::uint8_t unsigned8 = 0;
    AudioPcmConverter::EncodeSample(-1.0f, &unsigned8, AudioPcmNativeSampleType::Unsigned8);
    assert(unsigned8 == 0);
    assert(AudioPcmConverter::DecodeSample(&unsigned8, AudioPcmNativeSampleType::Unsigned8) == -1.0f);
    AudioPcmConverter::EncodeSample(1.0f, &unsigned8, AudioPcmNativeSampleType::Unsigned8);
    assert(unsigned8 == 255);
    assert(AudioPcmConverter::DecodeSample(&unsigned8, AudioPcmNativeSampleType::Unsigned8) == 1.0f);
    std::array<std::uint8_t, 3> signed24{};
    AudioPcmConverter::EncodeSample(-1.0f, signed24.data(), AudioPcmNativeSampleType::Signed24);
    assert(signed24[0] == 0x00 && signed24[1] == 0x00 && signed24[2] == 0x80);
    assert(AudioPcmConverter::DecodeSample(signed24.data(), AudioPcmNativeSampleType::Signed24) == -1.0f);
    float nan = std::numeric_limits<float>::quiet_NaN();
    assert(AudioPcmConverter::DecodeSample(&nan, AudioPcmNativeSampleType::Float32) == 0.0f);
    float encoded = 0.0f;
    AudioPcmConverter::EncodeSample(nan, &encoded, AudioPcmNativeSampleType::Float32);
    assert(encoded == 0.0f);

    // Allocation sizing rejects malformed formats and unsafe frame/byte budgets.
    std::size_t checkedSamples = 99, checkedBytes = 99;
    assert(TryGetAudioPcmBufferSize(source48, 256, checkedSamples, checkedBytes));
    assert(checkedSamples == 512 && checkedBytes == 512 * sizeof(float));
    assert(!TryGetAudioPcmBufferSize(source48, 0, checkedSamples, checkedBytes));
    assert(checkedSamples == 0 && checkedBytes == 0);
    assert(!TryGetAudioPcmBufferSize(source48, MaxAudioPcmBufferFrames + 1,
        checkedSamples, checkedBytes));
    assert(!TryGetAudioPcmBufferSize(7999, 2, 256, checkedSamples, checkedBytes));
    assert(!TryGetAudioPcmBufferSize(48000, 9, 256, checkedSamples, checkedBytes));
    assert(!TryGetAudioPcmBufferSize(
        AudioPcmFormat{48000, AudioPcmChannelLayout::Unknown}, 256,
        checkedSamples, checkedBytes));
    assert(!TryGetAudioPcmBufferSize(
        AudioPcmFormat{48000, static_cast<AudioPcmChannelLayout>(255)}, 256,
        checkedSamples, checkedBytes));

    // Invalid layouts, undersized input and undersized output fail without writes.
    AudioPcmConverter invalid(
        AudioPcmFormat{48000, AudioPcmChannelLayout::Unknown}, source48);
    assert(!invalid.IsValid());
    std::array<float, 2> tooSmall{};
    assert(!downsample.Convert(tooSmall, 2, tooSmall, outputFrames));
    assert(outputFrames == 0);

    return 0;
}
