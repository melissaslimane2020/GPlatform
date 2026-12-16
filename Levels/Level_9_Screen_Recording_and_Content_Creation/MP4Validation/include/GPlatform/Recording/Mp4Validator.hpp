#pragma once

#include <Windows.h>
#include <cstdint>
#include <filesystem>
#include <string>

namespace GPlatform::Creator::Detail
{
    struct Mp4ValidationReport
    {
        bool valid = false;
        std::uint32_t videoStreams = 0;
        std::uint32_t audioStreams = 0;
        std::uint64_t videoSamples = 0;
        std::uint64_t audioSamples = 0;
        std::wstring error;
    };

    // Opens the finalized container with Media Foundation, checks the encoded
    // stream types/format, and reads every stream to EOS before accepting it.
    [[nodiscard]] HRESULT ValidateFinalizedMp4(
        const std::filesystem::path& path,
        std::uint32_t expectedWidth,
        std::uint32_t expectedHeight,
        std::uint32_t expectedFramesPerSecond,
        std::uint64_t expectedVideoSamples,
        std::uint32_t expectedAudioStreams,
        Mp4ValidationReport& report) noexcept;
}
