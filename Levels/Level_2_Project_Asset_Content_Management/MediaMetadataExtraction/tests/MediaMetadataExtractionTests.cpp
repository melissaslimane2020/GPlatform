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

    const auto unknown = root / "unknown.payload";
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

    std::filesystem::remove_all(root, error);
    Require(!error, "test directory must be cleaned up");
    std::cout << "MediaMetadataExtraction contract tests passed\n";
    return EXIT_SUCCESS;
}
