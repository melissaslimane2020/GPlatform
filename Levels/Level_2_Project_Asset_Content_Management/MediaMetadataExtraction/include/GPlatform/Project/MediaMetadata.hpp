#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace GPlatform::Project
{
    // The variant index is part of the v6 registry serialization contract:
    // 0=string, 1=signed integer, 2=unsigned integer, 3=floating point,
    // 4=boolean, 5=binary bytes.
    using MetadataValue = std::variant<std::string, std::int64_t, std::uint64_t,
        double, bool, std::vector<std::uint8_t>>;

    struct MetadataTag
    {
        std::string nameSpace;
        std::string key;
        std::string sourceType;
        MetadataValue value = std::string{};
        // Exact provider string representation, when a safe textual view exists.
        std::string rawText;
    };

    enum class MetadataFieldStatus : std::uint8_t
    {
        Present,
        Missing,
        Invalid
    };

    struct MetadataFieldProvenance
    {
        std::string fieldName;
        std::string providerId;
        std::string sourceNamespace;
        std::string sourceKey;
        std::string rawValue;
        std::string normalizedValue;
        std::string unit;
        MetadataFieldStatus status = MetadataFieldStatus::Missing;
        std::uint32_t sourceStreamIndex = 0;
        bool hasSourceStreamIndex = false;
    };

    // Values are sourced from a decoder/provider. Zero or empty remains
    // "not reported"; this model never manufactures technical facts.
    struct IccProfileDescriptor
    {
        std::uint32_t declaredProfileBytes = 0;
        std::string deviceClass, colorSpace, connectionSpace, renderingIntent, profileVersion;
        bool headerValid = false;
    };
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
        std::uint32_t averageBitrate = 0, channelMask = 0;
        std::string channelLayout;
        std::uint64_t duration100ns = 0;
        std::string colorPrimaries, transferFunction, yuvMatrix, nominalRange;
        bool hdrTransfer = false;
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
        // Compatibility string view retained for existing consumers.
        std::vector<std::pair<std::string, std::string>> metadataTags;
        std::vector<MetadataTag> typedMetadataTags;
        std::vector<MediaStreamMetadata> streams;
        std::vector<MetadataFieldProvenance> fieldProvenance;
        IccProfileDescriptor iccProfile;
        std::string imageColorSpace, imageColorContextType;
        std::uint32_t averageBitrate = 0, audioChannelMask = 0;
        std::string audioChannelLayout;
        bool hdrContent = false;
        bool imageMetadataAvailable = false;
        bool mediaMetadataAvailable = false;
    };
}
