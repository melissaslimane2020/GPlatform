#include "GPlatform/Project/MediaMetadataExtractor.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stop_token>
#include <cstdint>
#include <vector>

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
    using Bytes = std::vector<std::uint8_t>;
    void FourCC(Bytes& out, const char* value) { out.insert(out.end(), value, value + 4); }
    void U16(Bytes& out, std::uint16_t value)
    { out.push_back(static_cast<std::uint8_t>(value)); out.push_back(static_cast<std::uint8_t>(value >> 8)); }
    void U32(Bytes& out, std::uint32_t value)
    { for (unsigned shift = 0; shift < 32; shift += 8) out.push_back(static_cast<std::uint8_t>(value >> shift)); }
    void Chunk(Bytes& out, const char* id, const Bytes& payload)
    {
        FourCC(out, id); U32(out, static_cast<std::uint32_t>(payload.size()));
        out.insert(out.end(), payload.begin(), payload.end());
        if ((payload.size() & 1U) != 0) out.push_back(0);
    }
    void List(Bytes& out, const char* type, const Bytes& children)
    {
        Bytes payload; FourCC(payload, type);
        payload.insert(payload.end(), children.begin(), children.end());
        Chunk(out, "LIST", payload);
    }
    Bytes MakePcmWave()
    {
        Bytes format; U16(format, 1); U16(format, 1); U32(format, 8000);
        U32(format, 16000); U16(format, 2); U16(format, 16);
        Bytes samples(1600, 0), wave;
        FourCC(wave, "WAVE"); Chunk(wave, "fmt ", format); Chunk(wave, "data", samples);
        Bytes riff; FourCC(riff, "RIFF"); U32(riff, static_cast<std::uint32_t>(wave.size()));
        riff.insert(riff.end(), wave.begin(), wave.end()); return riff;
    }
    Bytes MakeUncompressedAvi()
    {
        Bytes avih;
        U32(avih, 1000000); U32(avih, 4); U32(avih, 0); U32(avih, 0x10);
        U32(avih, 1); U32(avih, 0); U32(avih, 1); U32(avih, 4);
        U32(avih, 1); U32(avih, 1); for (int i = 0; i < 4; ++i) U32(avih, 0);
        Bytes strh; FourCC(strh, "vids"); FourCC(strh, "DIB ");
        U32(strh, 0); U16(strh, 0); U16(strh, 0); U32(strh, 0);
        U32(strh, 1); U32(strh, 1); U32(strh, 0); U32(strh, 1);
        U32(strh, 4); U32(strh, 0xffffffff); U32(strh, 0);
        U16(strh, 0); U16(strh, 0); U16(strh, 1); U16(strh, 1);
        Bytes strf; U32(strf, 40); U32(strf, 1); U32(strf, 1);
        U16(strf, 1); U16(strf, 24); U32(strf, 0); U32(strf, 4);
        U32(strf, 0); U32(strf, 0); U32(strf, 0); U32(strf, 0);
        Bytes streamList; Chunk(streamList, "strh", strh); Chunk(streamList, "strf", strf);
        Bytes headerList; Chunk(headerList, "avih", avih); List(headerList, "strl", streamList);
        Bytes frame{0, 0, 255, 0}, movieList; Chunk(movieList, "00db", frame);
        Bytes avi; FourCC(avi, "AVI "); List(avi, "hdrl", headerList); List(avi, "movi", movieList);
        Bytes index; FourCC(index, "00db"); U32(index, 0x10); U32(index, 4); U32(index, 4);
        Chunk(avi, "idx1", index);
        Bytes riff; FourCC(riff, "RIFF"); U32(riff, static_cast<std::uint32_t>(avi.size()));
        riff.insert(riff.end(), avi.begin(), avi.end()); return riff;
    }
    void WriteBytes(const std::filesystem::path& path, const Bytes& bytes)
    {
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }

    void AppendBigEndian(Bytes& out, std::uint32_t value)
    {
        out.push_back(static_cast<std::uint8_t>(value >> 24));
        out.push_back(static_cast<std::uint8_t>(value >> 16));
        out.push_back(static_cast<std::uint8_t>(value >> 8));
        out.push_back(static_cast<std::uint8_t>(value));
    }

    std::uint32_t PngCrc32(const Bytes& bytes)
    {
        std::uint32_t crc = 0xffffffffU;
        for (const auto byte : bytes)
        {
            crc ^= byte;
            for (int bit = 0; bit < 8; ++bit)
                crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1U)));
        }
        return crc ^ 0xffffffffU;
    }

    Bytes MakePngWithText(const unsigned char* original, std::size_t originalSize)
    {
        Bytes result(original, original + originalSize - 12); // Keep IEND as the final chunk.
        const std::string text = std::string("Title", 5) + '\0' + "  Typed  metadata sample  ";
        Bytes chunkData;
        FourCC(chunkData, "tEXt");
        chunkData.insert(chunkData.end(), text.begin(), text.end());
        AppendBigEndian(result, static_cast<std::uint32_t>(text.size()));
        result.insert(result.end(), chunkData.begin(), chunkData.end());
        AppendBigEndian(result, PngCrc32(chunkData));
        result.insert(result.end(), original + originalSize - 12, original + originalSize);
        return result;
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

    const auto wavePath = root / "tone.wav";
    WriteBytes(wavePath, MakePcmWave());
    MetadataExtractionRequest audioRequest{};
    audioRequest.sourcePath = wavePath;
    audioRequest.declaredKind = MediaKind::Audio;
    result = ExtractMetadata(audioRequest);
    Require(result.detectedKind == MediaKind::Audio &&
        result.outcome == MetadataExtractionOutcome::Success &&
        result.metadata.mediaMetadataAvailable,
        "Media Foundation must inspect the generated valid PCM WAV fixture");
    Require(result.metadata.audioSampleRate == 8000 &&
        result.metadata.audioChannels == 1 && result.metadata.audioBitsPerSample == 16,
        "Media Foundation must report exact PCM WAV sample rate, channel count and precision");
    bool foundAudioStream = false;
    for (const auto& stream : result.metadata.streams)
        foundAudioStream = foundAudioStream ||
            (stream.majorType == "Audio" && stream.sampleRate == 8000 &&
             stream.channels == 1 && stream.bitsPerSample == 16 &&
             stream.duration100ns == 1000000);
    Require(foundAudioStream,
        "Media Foundation must retain PCM properties and the independently measured 100 ms stream duration");

    const auto aviPath = root / "single-frame.avi";
    WriteBytes(aviPath, MakeUncompressedAvi());
    MetadataExtractionRequest videoRequest{};
    videoRequest.sourcePath = aviPath;
    videoRequest.declaredKind = MediaKind::Video;
    result = ExtractMetadata(videoRequest);
    Require(result.detectedKind == MediaKind::Video &&
        result.outcome == MetadataExtractionOutcome::Success &&
        result.metadata.mediaMetadataAvailable,
        "Media Foundation must inspect the generated valid uncompressed AVI fixture");
    Require(result.metadata.width == 1 && result.metadata.height == 1,
        "Media Foundation must report exact dimensions from the single-frame AVI fixture");
    bool foundVideoStream = false;
    for (const auto& stream : result.metadata.streams)
        foundVideoStream = foundVideoStream ||
            (stream.majorType == "Video" && stream.width == 1 && stream.height == 1 &&
             stream.duration100ns == 10000000);
    Require(foundVideoStream,
        "Media Foundation stream inventory must retain AVI dimensions and the independently measured one-second stream duration");
    bool foundVideoStreamProvenance = false;
    for (const auto& field : result.metadata.fieldProvenance)
        foundVideoStreamProvenance = foundVideoStreamProvenance ||
            (field.fieldName == "stream.width" && field.hasSourceStreamIndex &&
             field.sourceStreamIndex == result.metadata.streams.front().streamIndex &&
             field.status == MetadataFieldStatus::Present);
    Require(foundVideoStreamProvenance,
        "Media Foundation stream field provenance must reference the actual stream identifier");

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
    MetadataExtractionRequest invalidBudget{};
    invalidBudget.sourcePath = unknown;
    invalidBudget.options.maximumTagCount = 4097;
    result = ExtractMetadata(invalidBudget);
    Require(result.outcome == MetadataExtractionOutcome::InvalidInput &&
        !result.diagnostics.empty() &&
        result.diagnostics.front().code == MetadataDiagnosticCode::InvalidOptions,
        "resource options above the hard persistence/security ceilings must be rejected");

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
    const auto taggedPng = root / "typed-text.png";
    WriteBytes(taggedPng, MakePngWithText(pngBytes, sizeof(pngBytes)));
    MetadataExtractionRequest typedImageRequest = validImage;
    typedImageRequest.sourcePath = taggedPng;
    result = ExtractMetadata(typedImageRequest);
    Require(result.HasUsableMetadata() &&
        (result.outcome == MetadataExtractionOutcome::Success ||
         result.outcome == MetadataExtractionOutcome::Partial) &&
        !result.metadata.typedMetadataTags.empty(),
        "WIC must expose a PNG tEXt property through the typed metadata contract");
    bool foundTypedTitle = false;
    for (const auto& tag : result.metadata.typedMetadataTags)
        foundTypedTitle = foundTypedTitle ||
            (tag.key.find("Title") != std::string::npos &&
             std::holds_alternative<std::string>(tag.value) &&
             std::get<std::string>(tag.value) == "  Typed  metadata sample  ");
    Require(foundTypedTitle,
        "WIC must preserve the exact PNG tEXt source string as a typed metadata tag");
    bool foundNormalizedTitle = false;
    for (const auto& tag : result.metadata.typedMetadataTags)
        foundNormalizedTitle = foundNormalizedTitle ||
            (tag.key == "normalized/Title" &&
             tag.sourceType == "GPlatform.FieldNormalizer" &&
             std::holds_alternative<std::string>(tag.value) &&
             std::get<std::string>(tag.value) == "Typed metadata sample" &&
             tag.rawText == "  Typed  metadata sample  ");
    Require(foundNormalizedTitle,
        "field-specific title normalization must retain normalized and original values separately");
    bool foundTypedTitleProvenance = false;
    for (const auto& field : result.metadata.fieldProvenance)
        foundTypedTitleProvenance = foundTypedTitleProvenance ||
            (field.fieldName == "image.tag" &&
             field.sourceKey.find("Title") != std::string::npos &&
             field.rawValue == "Typed metadata sample" &&
             field.providerId == "windows.wic.image");
    Require(foundTypedTitleProvenance,
        "typed WIC tag values must retain their source namespace/key provenance");
    MetadataExtractionRequest boundedTypedImage = typedImageRequest;
    boundedTypedImage.options.maximumMetadataBytes = 1;
    result = ExtractMetadata(boundedTypedImage);
    Require(result.outcome == MetadataExtractionOutcome::Partial &&
        result.metadata.typedMetadataTags.empty() && result.metadata.metadataTags.empty(),
        "typed WIC tags must obey the same aggregate metadata byte budget as compatibility tags");
    Require(result.providerId == "windows.wic.image" &&
        result.schemaVersion == MetadataExtractionResult::CurrentSchemaVersion &&
        result.sourceSizeBytes == sizeof(pngBytes) && result.elapsed.count() > 0,
        "typed result must report provider identity, schema, source size and elapsed time");
    Require(result.metadata.sha256.empty(),
        "MediaMetadataExtraction must not calculate a SHA-256 value");
    bool foundWidthProvenance = false;
    for (const auto& field : result.metadata.fieldProvenance)
        foundWidthProvenance = foundWidthProvenance ||
            (field.fieldName == "image.width" &&
             field.status == MetadataFieldStatus::Present &&
             field.rawValue == "1" && field.normalizedValue == "1" &&
             field.unit == "pixels" && field.providerId == "windows.wic.image");
    Require(foundWidthProvenance,
        "image dimensions must include field-level provider provenance");
    Require(result.metadata.fieldProvenance.size() >= 2 &&
        result.metadata.fieldProvenance.front().providerId == result.providerId,
        "field-level provenance must travel with the value-owned AssetMetadata contract");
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
