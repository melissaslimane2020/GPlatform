#include "GPlatform/Project/MediaMetadataExtractor.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stop_token>

namespace
{
    void Require(bool condition, const char* message)
    {
        if (!condition)
        {
            std::cerr << "FAILED: " << message << '\n';
            std::exit(EXIT_FAILURE);
        }
    }
}

int main()
{
    using namespace GPlatform::Project;

    MetadataExtractionRequest empty{};
    auto result = ExtractMetadata(empty);
    Require(result.outcome == MetadataExtractionOutcome::InvalidInput,
        "empty source path must be rejected");
    Require(!result.diagnostics.empty() &&
        result.diagnostics.front().code == MetadataDiagnosticCode::EmptyPath,
        "empty path must have a structured diagnostic");

    std::stop_source cancellation;
    cancellation.request_stop();
    MetadataExtractionRequest cancelled{};
    cancelled.sourcePath = "not-opened.png";
    cancelled.options.cancellation = cancellation.get_token();
    result = ExtractMetadata(cancelled);
    Require(result.outcome == MetadataExtractionOutcome::Cancelled,
        "pre-cancelled request must not open a source");

    const auto root = std::filesystem::temp_directory_path() / "GPlatform.MediaMetadataExtraction.Tests";
    std::error_code error;
    std::filesystem::remove_all(root, error);
    std::filesystem::create_directories(root, error);
    Require(!error, "test directory must be created");

    const auto unknown = root / "unknown.png";
    {
        std::ofstream file(unknown, std::ios::binary);
        file << "not a media signature";
    }

    MetadataExtractionRequest unsupported{};
    unsupported.sourcePath = unknown;
    result = ExtractMetadata(unsupported);
    Require(result.outcome == MetadataExtractionOutcome::Unsupported,
        "unknown content signature must be unsupported even when the file exists");
    Require(result.detectedKind == MediaKind::Unknown,
        "unknown content must not be guessed from a filename extension");

    const auto truncatedPng = root / "truncated.png";
    {
        constexpr unsigned char signature[] = {0x89,0x50,0x4e,0x47,0x0d,0x0a,0x1a,0x0a};
        std::ofstream file(truncatedPng, std::ios::binary);
        file.write(reinterpret_cast<const char*>(signature), static_cast<std::streamsize>(sizeof(signature)));
    }
    MetadataExtractionRequest malformed{};
    malformed.sourcePath = truncatedPng;
    result = ExtractMetadata(malformed);
    Require(result.detectedKind == MediaKind::Image &&
        result.outcome == MetadataExtractionOutcome::Failed,
        "a recognized but truncated PNG must reach WIC and fail rather than be accepted by signature alone");

    MetadataExtractionRequest oversized{};
    oversized.sourcePath = unknown;
    oversized.options.maximumInputBytes = 4;
    result = ExtractMetadata(oversized);
    Require(result.outcome == MetadataExtractionOutcome::InvalidInput,
        "input byte budget must be enforced before provider invocation");
    Require(!result.diagnostics.empty() &&
        result.diagnostics.front().code == MetadataDiagnosticCode::InputTooLarge,
        "oversized input must have a specific diagnostic");

    MetadataExtractionRequest imageHint{};
    imageHint.sourcePath = unknown;
    imageHint.declaredKind = MediaKind::Image;
    result = ExtractMetadata(imageHint);
    Require(result.outcome == MetadataExtractionOutcome::Unsupported &&
        result.detectedKind == MediaKind::Unknown,
        "declared kind is a hint and cannot override unknown source bytes");

    const auto png = root / "one-pixel.png";
    constexpr unsigned char pngBytes[] = {
        0x89,0x50,0x4e,0x47,0x0d,0x0a,0x1a,0x0a,
        0x00,0x00,0x00,0x0d,0x49,0x48,0x44,0x52,
        0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x01,
        0x08,0x06,0x00,0x00,0x00,0x1f,0x15,0xc4,0x89,
        0x00,0x00,0x00,0x0b,0x49,0x44,0x41,0x54,
        0x78,0x9c,0x63,0x60,0x00,0x02,0x00,0x00,0x05,0x00,0x01,
        0x7a,0x5e,0xab,0x3f,0x00,0x00,0x00,0x00,0x49,0x45,0x4e,0x44,
        0xae,0x42,0x60,0x82
    };
    {
        std::ofstream file(png, std::ios::binary);
        file.write(reinterpret_cast<const char*>(pngBytes), static_cast<std::streamsize>(sizeof(pngBytes)));
    }
    MetadataExtractionRequest validImage{};
    validImage.sourcePath = png;
    validImage.declaredKind = MediaKind::Video; // Deliberately incorrect hint.
    result = ExtractMetadata(validImage);
    Require(result.detectedKind == MediaKind::Image,
        "PNG signature must determine the actual media kind");
    Require(result.outcome == MetadataExtractionOutcome::Success &&
        result.metadata.imageMetadataAvailable,
        "WIC must extract metadata from the valid one-pixel PNG fixture");
    Require(result.metadata.width == 1 && result.metadata.height == 1,
        "WIC must report the fixture's exact dimensions");
    Require(result.providerId == "windows.wic.image" &&
        result.schemaVersion == MetadataExtractionResult::CurrentSchemaVersion &&
        result.sourceSizeBytes == sizeof(pngBytes) && result.elapsed.count() > 0,
        "typed result must report provider identity, schema, source size and elapsed time");
    Require(result.metadata.sha256.empty(),
        "MediaMetadataExtraction must not calculate a SHA-256 value");
    bool foundWidthProvenance = false;
    for (const auto& field : result.fieldProvenance)
        foundWidthProvenance = foundWidthProvenance ||
            (field.fieldName == "image.width" &&
             field.status == MetadataFieldStatus::Present &&
             field.rawValue == "1" && field.normalizedValue == "1" &&
             field.unit == "pixels" && field.providerId == "windows.wic.image");
    Require(foundWidthProvenance,
        "image dimensions must include field-level provider provenance");
    MetadataExtractionRequest boundedResult = validImage;
    boundedResult.options.maximumMetadataBytes = 1;
    result = ExtractMetadata(boundedResult);
    Require(result.outcome == MetadataExtractionOutcome::Partial &&
        result.metadata.imageMetadataAvailable,
        "metadata budget exhaustion must preserve usable fields and report a partial result");
    bool foundTruncation = false;
    for (const auto& diagnostic : result.diagnostics)
        foundTruncation = foundTruncation ||
            diagnostic.code == MetadataDiagnosticCode::MetadataTruncated;
    Require(foundTruncation, "metadata budget exhaustion must be diagnosable");
    bool foundMismatch = false;
    for (const auto& diagnostic : result.diagnostics)
        foundMismatch = foundMismatch || diagnostic.code == MetadataDiagnosticCode::DeclaredKindMismatch;
    Require(foundMismatch, "a mismatching declared kind must be reported");

    const auto wrongExtension = root / "png-disguised-as-video.mp4";
    std::filesystem::copy_file(png, wrongExtension,
        std::filesystem::copy_options::overwrite_existing, error);
    Require(!error, "could not create extension-mismatch fixture");
    MetadataExtractionRequest extensionMismatch{};
    extensionMismatch.sourcePath = wrongExtension;
    result = ExtractMetadata(extensionMismatch);
    Require(result.detectedKind == MediaKind::Image,
        "content signature must outrank a misleading media extension");
    bool foundExtensionMismatch = false;
    for (const auto& diagnostic : result.diagnostics)
        foundExtensionMismatch = foundExtensionMismatch ||
            diagnostic.code == MetadataDiagnosticCode::ExtensionKindMismatch;
    Require(foundExtensionMismatch, "extension/signature mismatch must be diagnosed");

    const auto linkedPng = root / "linked.png";
    std::filesystem::create_symlink(png, linkedPng, error);
    if (!error)
    {
        MetadataExtractionRequest linkedSource{};
        linkedSource.sourcePath = linkedPng;
        result = ExtractMetadata(linkedSource);
        Require(result.outcome == MetadataExtractionOutcome::InvalidInput &&
            !result.diagnostics.empty() &&
            result.diagnostics.front().code == MetadataDiagnosticCode::SymbolicLinkRejected,
            "the extraction boundary must reject final-component reparse/symlink sources");
    }
    error.clear();

    MetadataExtractionRequest directorySource{};
    directorySource.sourcePath = root;
    result = ExtractMetadata(directorySource);
    Require(result.outcome == MetadataExtractionOutcome::InvalidInput &&
        !result.diagnostics.empty() &&
        result.diagnostics.front().code == MetadataDiagnosticCode::NotRegularFile,
        "directories must be rejected as media sources");

    std::filesystem::remove_all(root, error);
    Require(!error, "test directory must be cleaned up");
    std::cout << "MediaMetadataExtraction contract tests passed\n";
    return EXIT_SUCCESS;
}
