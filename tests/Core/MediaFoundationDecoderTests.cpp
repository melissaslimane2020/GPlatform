#include "GPlatform/Media/MediaFoundationDecoder.hpp"

#include <Windows.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace
{
    void WriteU16(std::ofstream& out, std::uint16_t value)
    {
        const char bytes[]{static_cast<char>(value & 0xff), static_cast<char>((value >> 8) & 0xff)};
        out.write(bytes, sizeof(bytes));
    }
    void WriteU32(std::ofstream& out, std::uint32_t value)
    {
        const char bytes[]{static_cast<char>(value & 0xff), static_cast<char>((value >> 8) & 0xff),
            static_cast<char>((value >> 16) & 0xff), static_cast<char>((value >> 24) & 0xff)};
        out.write(bytes, sizeof(bytes));
    }

    bool CreatePcmWave(const std::filesystem::path& path)
    {
        constexpr std::uint32_t sampleRate = 48000;
        constexpr std::uint16_t channels = 2;
        constexpr std::uint16_t bits = 16;
        constexpr std::uint32_t frames = sampleRate * 2;
        constexpr std::uint32_t dataBytes = frames * channels * (bits / 8);
        std::ofstream out(path, std::ios::binary);
        if (!out) return false;
        out.write("RIFF", 4); WriteU32(out, 36 + dataBytes); out.write("WAVE", 4);
        out.write("fmt ", 4); WriteU32(out, 16); WriteU16(out, 1); WriteU16(out, channels);
        WriteU32(out, sampleRate); WriteU32(out, sampleRate * channels * (bits / 8));
        WriteU16(out, channels * (bits / 8)); WriteU16(out, bits);
        out.write("data", 4); WriteU32(out, dataBytes);
        for (std::uint32_t i = 0; i < frames; ++i)
        {
            const auto value = static_cast<std::int16_t>(std::sin(2.0 * 3.141592653589793 * 440.0 * i / sampleRate) * 12000.0);
            WriteU16(out, static_cast<std::uint16_t>(value));
            WriteU16(out, static_cast<std::uint16_t>(value));
        }
        return static_cast<bool>(out);
    }

    bool WaitForSample(GPlatform::Media::MediaFoundationDecoder& decoder,
        GPlatform::Media::DecodedSample& sample, std::chrono::milliseconds timeout)
    {
        return decoder.WaitPopSample(sample, timeout);
    }
}

int main()
{
    using namespace GPlatform::Media;
    const auto path = std::filesystem::temp_directory_path() /
        (L"GPlatformDecoderTest_" + std::to_wstring(GetCurrentProcessId()) + L".wav");
    if (!CreatePcmWave(path)) return 1;

    DecoderConfig config;
    config.kind = DecoderStreamKind::Audio;
    config.audioOutputSampleRate = 48000;
    config.audioOutputChannels = 2;
    config.queueCapacity = 4;

    MediaFoundationDecoder first;
    MediaFoundationDecoder second;
    if (!first.Open(path, config) || !second.Open(path, config))
    {
        first.Close(); second.Close(); std::filesystem::remove(path); return 2;
    }

    DecodedSample a, b;
    if (!WaitForSample(first, a, std::chrono::seconds(3)) ||
        !WaitForSample(second, b, std::chrono::seconds(3)))
    {
        first.Close(); second.Close(); std::filesystem::remove(path); return 3;
    }
    if (a.kind != DecoderStreamKind::Audio || a.sampleRate != 48000 || a.channels != 2 ||
        a.bytesPerSample != sizeof(float) || a.data.empty() || a.presentationTime < 0 ||
        a.data.size() % (a.channels * sizeof(float)) != 0)
    {
        first.Close(); second.Close(); std::filesystem::remove(path); return 4;
    }
    float decodedValues[16]{};
    const auto inspectedBytes = (std::min)(a.data.size(), sizeof(decodedValues));
    std::memcpy(decodedValues, a.data.data(), inspectedBytes);
    bool hasSignal = false;
    for (std::size_t i = 0; i < inspectedBytes / sizeof(float); ++i)
    {
        if (!std::isfinite(decodedValues[i]))
        {
            first.Close(); second.Close(); std::filesystem::remove(path); return 8;
        }
        hasSignal = hasSignal || std::abs(decodedValues[i]) > 0.001f;
    }
    if (!hasSignal)
    {
        first.Close(); second.Close(); std::filesystem::remove(path); return 9;
    }

    DecodedSample nextAudioBlock;
    if (!WaitForSample(first, nextAudioBlock, std::chrono::seconds(3)) ||
        nextAudioBlock.presentationTime < a.presentationTime)
    {
        first.Close(); second.Close(); std::filesystem::remove(path); return 10;
    }

    if (!first.Seek(5 * GPlatform::Timeline::TicksPerSecond / 10))
    {
        first.Close(); second.Close(); std::filesystem::remove(path); return 5;
    }
    DecodedSample afterSeek;
    if (!WaitForSample(first, afterSeek, std::chrono::seconds(3)) ||
        afterSeek.presentationTime < 4 * GPlatform::Timeline::TicksPerSecond / 10)
    {
        first.Close(); second.Close(); std::filesystem::remove(path); return 6;
    }

    // Drain the complete stream through the bounded queue. Backpressure must
    // pause the producer rather than dropping decoded audio samples.
    GPlatform::Timeline::Tick previousPts = afterSeek.presentationTime;
    for (;;)
    {
        DecodedSample drained;
        if (first.WaitPopSample(drained, std::chrono::seconds(3)))
        {
            if (drained.presentationTime < previousPts)
            {
                first.Close(); second.Close(); std::filesystem::remove(path); return 11;
            }
            previousPts = drained.presentationTime;
            continue;
        }
        const auto drainStatus = first.GetStatus();
        if (drainStatus.state == DecoderState::EndOfStream) break;
        first.Close(); second.Close(); std::filesystem::remove(path); return 12;
    }

    const auto firstStatus = first.GetStatus();
    const auto secondStatus = second.GetStatus();
    first.Close(); second.Close(); std::filesystem::remove(path);
    if (firstStatus.samplesDecoded == 0 || secondStatus.samplesDecoded == 0 ||
        firstStatus.samplesDropped != 0 || secondStatus.samplesDropped != 0) return 7;
    return 0;
}
