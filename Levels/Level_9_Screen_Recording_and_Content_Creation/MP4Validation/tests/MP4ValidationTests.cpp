#include "GPlatform/Recording/Mp4Validator.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <filesystem>
#include <string>

namespace
{
    using GPlatform::Creator::Detail::Mp4ValidationReport;
    using GPlatform::Creator::Detail::ValidateFinalizedMp4;

    struct InvalidMetadataCase
    {
        const wchar_t* name;
        std::filesystem::path path;
        std::uint32_t width;
        std::uint32_t height;
        std::uint32_t framesPerSecond;
        std::uint64_t expectedVideoSamples;
        std::uint32_t expectedAudioStreams;
    };

    void CheckInvalidMetadataIsRejectedAndReportIsReset()
    {
        // Every invalid field must be rejected before Media Foundation attempts
        // to open a file. This keeps the argument-contract tests deterministic
        // and independent of installed codecs, media files, and MF startup.
        const std::array<InvalidMetadataCase, 5> cases{{
            {L"empty path", {}, 1920, 1080, 30, 120, 1},
            {L"zero width", L"not-opened.mp4", 0, 1080, 30, 120, 1},
            {L"zero height", L"not-opened.mp4", 1920, 0, 30, 120, 1},
            {L"zero frame rate", L"not-opened.mp4", 1920, 1080, 0, 120, 1},
            {L"all required dimensions invalid", {}, 0, 0, 0, 0, 0},
        }};

        for (const auto& test : cases)
        {
            Mp4ValidationReport report{};
            report.valid = true;
            report.videoStreams = 7;
            report.audioStreams = 5;
            report.videoSamples = 101;
            report.audioSamples = 202;
            report.error = L"stale result must be cleared";

            const HRESULT result = ValidateFinalizedMp4(
                test.path,
                test.width,
                test.height,
                test.framesPerSecond,
                test.expectedVideoSamples,
                test.expectedAudioStreams,
                report);

            assert(result == E_INVALIDARG);
            assert(!report.valid);
            assert(report.videoStreams == 0);
            assert(report.audioStreams == 0);
            assert(report.videoSamples == 0);
            assert(report.audioSamples == 0);
            assert(!report.error.empty());
        }
    }
}

int main()
{
    CheckInvalidMetadataIsRejectedAndReportIsReset();
    return 0;
}
