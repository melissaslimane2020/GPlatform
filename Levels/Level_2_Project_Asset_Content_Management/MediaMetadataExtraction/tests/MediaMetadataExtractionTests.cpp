#include "GPlatform/Project/MediaMetadataExtractor.hpp"
#include "GPlatform/Project/MetadataFieldParsers.hpp"
#include <cmath>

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
    Bytes MakeMultiStreamAvi()
    {
        Bytes mainHeader;
        U32(mainHeader, 1000000); U32(mainHeader, 176400); U32(mainHeader, 0);
        U32(mainHeader, 0x10); U32(mainHeader, 2); U32(mainHeader, 0);
        U32(mainHeader, 4); U32(mainHeader, 35280);
        U32(mainHeader, 2); U32(mainHeader, 2);
        for (int i = 0; i < 4; ++i) U32(mainHeader, 0);

        auto makeVideoList = [](std::uint32_t width, std::uint32_t height, std::uint32_t frames)
        {
            Bytes strh; FourCC(strh, "vids"); FourCC(strh, "DIB ");
            U32(strh, 0); U16(strh, 0); U16(strh, 0); U32(strh, 0);
            U32(strh, 1); U32(strh, 1); U32(strh, 0); U32(strh, frames);
            const auto stride = ((width * 3U + 3U) / 4U) * 4U;
            U32(strh, stride * height); U32(strh, 0xffffffff); U32(strh, 0);
            U16(strh, 0); U16(strh, 0); U16(strh, static_cast<std::uint16_t>(width));
            U16(strh, static_cast<std::uint16_t>(height));
            Bytes strf; U32(strf, 40); U32(strf, width); U32(strf, height);
            U16(strf, 1); U16(strf, 24); U32(strf, 0); U32(strf, stride * height);
            U32(strf, 0); U32(strf, 0); U32(strf, 0); U32(strf, 0);
            Bytes stream; Chunk(stream, "strh", strh); Chunk(stream, "strf", strf);
            return stream;
        };
        auto makeAudioList = [](std::uint16_t channels, std::uint32_t sampleRate,
            std::uint16_t bits, std::uint32_t dataBytes)
        {
            const auto blockAlign = static_cast<std::uint16_t>(channels * (bits / 8U));
            const auto averageBytes = sampleRate * blockAlign;
            const auto sampleFrames = dataBytes / blockAlign;
            Bytes strh; FourCC(strh, "auds"); FourCC(strh, "\0\0\0\0");
            U32(strh, 0); U16(strh, 0); U16(strh, 0); U32(strh, 0);
            U32(strh, blockAlign); U32(strh, averageBytes); U32(strh, 0); U32(strh, sampleFrames);
            U32(strh, dataBytes); U32(strh, 0xffffffff); U32(strh, blockAlign);
            for (int i = 0; i < 4; ++i) U16(strh, 0);
            Bytes strf; U16(strf, 1); U16(strf, channels); U32(strf, sampleRate);
            U32(strf, averageBytes); U16(strf, blockAlign); U16(strf, bits); U16(strf, 0);
            Bytes stream; Chunk(stream, "strh", strh); Chunk(stream, "strf", strf);
            return stream;
        };

        Bytes headers; Chunk(headers, "avih", mainHeader);
        List(headers, "strl", makeVideoList(1, 1, 1));
        List(headers, "strl", makeVideoList(2, 2, 2));
        List(headers, "strl", makeAudioList(1, 8000, 16, 1600));
        List(headers, "strl", makeAudioList(2, 44100, 16, 35280));

        Bytes movie, index;
        std::uint32_t offset = 4; // Offsets in idx1 are relative to the movi list type.
        auto addIndexedChunk = [&](const char* id, const Bytes& payload, bool keyFrame)
        {
            FourCC(index, id); U32(index, keyFrame ? 0x10 : 0);
            U32(index, offset); U32(index, static_cast<std::uint32_t>(payload.size()));
            Chunk(movie, id, payload);
            offset += 8U + static_cast<std::uint32_t>(payload.size() + (payload.size() & 1U));
        };
        addIndexedChunk("00db", Bytes{0, 0, 0, 0}, true);
        addIndexedChunk("01db", Bytes(16, 0), true);
        addIndexedChunk("01db", Bytes(16, 0), true);
        addIndexedChunk("02wb", Bytes(1600, 0), false);
        addIndexedChunk("03wb", Bytes(35280, 0), false);

        Bytes avi; FourCC(avi, "AVI "); List(avi, "hdrl", headers); List(avi, "movi", movie);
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

void RunMetadataFieldParserTests()
{
 using namespace GPlatform::Project::MetadataFields;
 for(unsigned i=1;i<=8;++i) if(!NormalizeTag("Exif","Orientation",std::to_string(i))) std::exit(EXIT_FAILURE);
 Require(!NormalizeTag("Exif","Orientation","9"),"invalid orientation rejected");
 Require(NormalizeTag("/app1/ifd","{ushort=274}","6")==std::optional<std::string>("Rotate90CW"),"WIC numeric EXIF orientation mapping");
 Require(NormalizeTag("/app1/ifd","{ushort=36867}","2024:02:29 23:59:58")==std::optional<std::string>("2024-02-29T23:59:58"),"WIC numeric EXIF date mapping");
 Require(NormalizeTag("/app1/ifd","{ushort=33434}","1/125")==std::optional<std::string>("0.008"),"WIC numeric EXIF rational mapping");
 Require(NormalizeExifTag("DateTimeOriginal","2024:02:29 23:59:58")==std::optional<std::string>("2024-02-29T23:59:58"),"EXIF datetime");
 Require(!NormalizeExifTag("DateTimeOriginal","2023:02:29 23:59:58"),"invalid EXIF date");
 Require(NormalizeIptcTag("DateCreated","20240229")==std::optional<std::string>("2024-02-29"),"IPTC date");
 Require(NormalizeIptcTag("Caption-Abstract"," News   caption ")==std::optional<std::string>("News caption"),"IPTC caption");
 Require(NormalizeXmpTag("title"," XMP   title ")==std::optional<std::string>("XMP title"),"XMP title");
 Require(NormalizeXmpTag("subject"," one   two ")==std::optional<std::string>("one two"),"XMP subject");
 Require(NormalizeXmpTag("CreateDate","2024-02-29T23:59:58.125Z")==std::optional<std::string>("2024-02-29T23:59:58.125Z"),"XMP timezone date normalization");
 auto rational=ParseRational("1/125");Require(rational&&std::abs(*rational-.008)<1e-12,"EXIF rational");
 Require(!ParseRational("1/0"),"zero denominator rejected");
 Require(ParseBitrate("320000")==std::optional<std::uint64_t>(320000),"bitrate parse");
 Require(!ParseBitrate("0")&&!ParseBitrate("32kbps"),"invalid bitrate rejected");
 std::vector<std::uint8_t> icc(128,0);icc[3]=128;icc[8]=4;icc[9]=0x30;
 auto sig=[&](std::size_t p,const char* s){for(int i=0;i<4;++i)icc[p+i]=static_cast<std::uint8_t>(s[i]);};
 sig(12,"mntr");sig(16,"RGB ");sig(20,"XYZ ");sig(36,"acsp");
 auto profile=ParseIccHeader(icc);Require(profile&&profile->colorSpace=="RGB "&&profile->renderingIntent=="Perceptual","ICC header");
 icc[36]='x';Require(!ParseIccHeader(icc),"ICC signature validation");
 icc[36]='a';icc[3]=0;Require(!ParseIccHeader(icc),"ICC declared-size validation");
 icc[3]=128;icc[67]=4;Require(!ParseIccHeader(icc),"ICC rendering-intent validation");
 Require(DescribeHdrTransfer(14,true,false)=="PQ","PQ");Require(DescribeHdrTransfer(18,false,true)=="HLG","HLG");Require(DescribeHdrTransfer(1,false,false)=="SDR","SDR");
 Require(DescribeChannelLayout(3,2)=="FL+FR","stereo layout");
 Require(DescribeChannelLayout(63,6)=="FL+FR+FC+LFE+BL+BR","5.1 layout");
 Require(DescribeChannelLayout(0x63f,8).find("FL+FR+FC+LFE+BL+BR+SL+SR")==0,"7.1 side-channel layout");
 Require(DescribeChannelLayout(0,2)=="Unspecified (2 channels)","unspecified layout");
 Require(DescribeChannelLayout(0x80000000,1).find("Unknown(0x80000000)")!=std::string::npos,"unknown speaker bits");
 Require(FormatBitrate(128000)=="128000 bit/s"&&FormatBitrate(0).empty(),"bitrate format");
}

int main()
{
    RunMetadataFieldParserTests();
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

    // A real RIFF/AVI container fixture with two video and two audio streams.
    // The tracks deliberately differ in dimensions, sample rate, channel count
    // and duration so accidental cross-stream property assignment is observable.
    const auto multiAviPath = root / "four-stream.avi";
    WriteBytes(multiAviPath, MakeMultiStreamAvi());
    MetadataExtractionRequest multiVideoRequest{};
    multiVideoRequest.sourcePath = multiAviPath;
    multiVideoRequest.declaredKind = MediaKind::Video;
    result = ExtractMetadata(multiVideoRequest);
    Require(result.detectedKind == MediaKind::Video &&
        result.outcome == MetadataExtractionOutcome::Success &&
        result.metadata.streams.size() == 4,
        "Media Foundation must enumerate all four tracks in the multi-stream AVI fixture.");
    bool foundShortMonoAudio = false, foundLongStereoAudio = false;
    bool foundSmallVideo = false, foundLargeVideo = false;
    for (const auto& stream : result.metadata.streams)
    {
        if (stream.majorType == "Audio" && stream.sampleRate == 8000 &&
            stream.channels == 1 && stream.duration100ns == 1000000)
            foundShortMonoAudio = true;
        if (stream.majorType == "Audio" && stream.sampleRate == 44100 &&
            stream.channels == 2 && stream.duration100ns == 2000000)
            foundLongStereoAudio = true;
        if (stream.majorType == "Video" && stream.width == 1 &&
            stream.height == 1 && stream.duration100ns == 10000000)
            foundSmallVideo = true;
        if (stream.majorType == "Video" && stream.width == 2 &&
            stream.height == 2 && stream.duration100ns == 20000000)
            foundLargeVideo = true;
    }
    Require(foundShortMonoAudio && foundLongStereoAudio &&
        foundSmallVideo && foundLargeVideo,
        "Multi-stream AVI properties or per-track durations were mixed between audio/video tracks.");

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
