#pragma once

#include "GPlatform/Project/MediaMetadata.hpp"
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <stop_token>
#include <string>
#include <vector>

namespace GPlatform::Project
{
    // Neutral media kind. This module deliberately does not include or depend
    // on AssetRegistry's AssetType.
    enum class MediaKind : std::uint8_t
    {
        Unknown,
        Image,
        Audio,
        Video,
        AudioVideo
    };

    enum class MetadataExtractionOutcome : std::uint8_t
    {
        Success,
        Partial,
        Unsupported,
        InvalidInput,
        Cancelled,
        TimedOut,
        Failed
    };

    enum class MetadataDiagnosticCode : std::uint8_t
    {
        None,
        EmptyPath,
        MissingFile,
        NotRegularFile,
        SymbolicLinkRejected,
        InputTooLarge,
        UnsupportedKind,
        DeclaredKindMismatch,
        ExtensionKindMismatch,
        ProviderUnavailable,
        NoMetadataAvailable,
        MetadataTruncated,
        ProviderDurationExceeded,
        InvalidMetadataValue,
        Cancelled,
        ProviderFailure
    };

    struct MetadataDiagnostic
    {
        MetadataDiagnosticCode code = MetadataDiagnosticCode::None;
        std::string message;
        bool isError = false;
    };

    enum class MetadataFieldStatus : std::uint8_t
    {
        Present,
        Missing,
        Unsupported,
        Invalid,
        Conflicting,
        Truncated,
        Redacted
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

    struct MetadataExtractionOptions
    {
        std::uint64_t maximumInputBytes = 512ULL * 1024ULL * 1024ULL;
        std::uint64_t maximumMetadataBytes = 8ULL * 1024ULL * 1024ULL;
        std::uint32_t maximumTagCount = 4096;
        std::uint32_t maximumStreamCount = 256;
        std::uint32_t maximumProvenanceFields = 8192;
        std::uint32_t maximumTagValueBytes = 16384;
        std::uint32_t maximumIccProfileBytes = 4U * 1024U * 1024U;
        std::chrono::milliseconds maximumDuration{30000};
        bool retainIccProfile = true;
        std::stop_token cancellation;
    };

    struct MetadataExtractionRequest
    {
        std::filesystem::path sourcePath;
        MediaKind declaredKind = MediaKind::Unknown; // Hint only; provider still validates content.
        MetadataExtractionOptions options;
    };

    struct MetadataExtractionResult
    {
        static constexpr std::uint32_t CurrentSchemaVersion = 1;

        MetadataExtractionOutcome outcome = MetadataExtractionOutcome::Failed;
        std::uint32_t schemaVersion = CurrentSchemaVersion;
        std::string providerId;
        std::string providerVersion;
        MediaKind detectedKind = MediaKind::Unknown;
        AssetMetadata metadata;
        std::vector<MetadataDiagnostic> diagnostics;
        std::vector<MetadataFieldProvenance> fieldProvenance;
        std::uint64_t sourceSizeBytes = 0;
        std::uint64_t metadataBytes = 0;
        std::chrono::nanoseconds elapsed{};
        
        [[nodiscard]] bool HasUsableMetadata() const noexcept
        {
            return metadata.imageMetadataAvailable || metadata.mediaMetadataAvailable;
        }
    };

    // Typed, bounded entry point. The provider never computes or overwrites SHA-256.
    [[nodiscard]] MetadataExtractionResult ExtractMetadata(
        const MetadataExtractionRequest& request);

    // Compatibility adapter for existing AssetRegistry callers.
    [[nodiscard]] bool ExtractAssetMetadata(const std::filesystem::path& path,
        MediaKind kind, AssetMetadata& metadata);
}
