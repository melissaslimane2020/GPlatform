#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Project
{
    // Values are sourced from a decoder/provider. Zero or empty remains
    // "not reported"; this model never manufactures technical facts.
    struct MediaStreamMetadata
    {
        std::uint32_t streamIndex = 0;
        std::string majorType;
        std::string codec;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::uint32_t frameRateNumerator = 0;
        std::uint32_t frameRateDenominator = 0;
        std::uint32_t sampleRate = 0;
        std::uint32_t channels = 0;
        std::uint32_t bitsPerSample = 0;
    };

    struct AssetMetadata
    {
        std::uint64_t duration100ns = 0;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::uint32_t frameRateNumerator = 0;
        std::uint32_t frameRateDenominator = 0;
        std::uint32_t audioSampleRate = 0;
        std::uint32_t audioChannels = 0;
        std::uint32_t audioBitsPerSample = 0;
        std::string videoCodec;
        std::string audioCodec;
        // Owned and computed by AssetRegistry/content identity, never by this extractor.
        std::string sha256;
        std::vector<std::pair<std::string, std::string>> metadataTags;
        std::vector<MediaStreamMetadata> streams;
        bool imageMetadataAvailable = false;
        bool mediaMetadataAvailable = false;
    };
}
