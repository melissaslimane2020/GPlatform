#include "GPlatform/Project/AssetRegistry.hpp"

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <sstream>
#include <cstdint>
#include <variant>
#include <vector>
#include <thread>
#include <iterator>
#include <atomic>
#include <string>

namespace
{
    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    void WriteFile(const std::filesystem::path& path, const std::string& value)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output.write(value.data(), static_cast<std::streamsize>(value.size()));
        Require(static_cast<bool>(output), "Could not write test fixture.");
    }

    std::string EncodeFixtureString(const std::string& value)
    {
        static constexpr char digits[] = "0123456789abcdef";
        std::string encoded(value.size() * 2, '\0');
        for (std::size_t i = 0; i < value.size(); ++i)
        {
            const auto byte = static_cast<unsigned char>(value[i]);
            encoded[i * 2] = digits[byte >> 4];
            encoded[i * 2 + 1] = digits[byte & 0x0f];
        }
        return encoded;
    }
}

int main()
{
    using namespace GPlatform::Project;
    const auto root = std::filesystem::temp_directory_path() /
        L"gplatform-asset-registry-security-tests";
    std::error_code error;
    std::filesystem::remove_all(root, error);
    error.clear();
    std::filesystem::create_directories(root / L"Assets", error);
    Require(!error, "Could not create temporary project root.");

    const auto assetPath = root / L"Assets" / L"nested" / L"asset.bin";
    const auto outsidePath = root.parent_path() / L"gplatform-registry-outside.bin";
    WriteFile(assetPath, "stable asset bytes");
    WriteFile(outsidePath, "must never be indexed");

    const auto imagePath = root / L"Assets" / L"nested" / L"one-pixel.png";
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
        std::filesystem::create_directories(imagePath.parent_path());
        std::ofstream image(imagePath, std::ios::binary | std::ios::trunc);
        image.write(reinterpret_cast<const char*>(pngBytes),
            static_cast<std::streamsize>(sizeof(pngBytes)));
        Require(static_cast<bool>(image), "Could not write WIC integration fixture.");
    }

    AssetRegistry registry;
    Require(registry.Scan(root, L"Assets"), "Valid asset root was rejected.");
    const auto* indexedImage = registry.FindByPath(L"Assets/nested/one-pixel.png");
    Require(indexedImage && indexedImage->metadata.imageMetadataAvailable,
        "AssetRegistry did not persist WIC metadata from the module's typed extraction result.");
    Require(indexedImage->metadata.width == 1 && indexedImage->metadata.height == 1,
        "AssetRegistry stored incorrect image dimensions from MediaMetadataExtraction.");
    Require(indexedImage->metadata.sha256 ==
        "43739c566e26fd7cb88f69d3864ea34740372f5ee99acac169e090beffbce5c6",
        "AssetRegistry must assign the verified SHA-256 digest for the exact PNG fixture bytes.");
    AssetMetadata compatibilityMetadata{};
    Require(ExtractAssetMetadata(imagePath, AssetType::Texture, compatibilityMetadata) &&
        compatibilityMetadata.width == 1 && compatibilityMetadata.height == 1,
        "AssetRegistry must retain the legacy AssetType extraction adapter during migration.");
    Require(compatibilityMetadata.sha256.empty(),
        "the extractor must not compute or imply content identity outside AssetRegistry.");
    AssetRegistry replacementSource;
    Require(replacementSource.Scan(root, L"Assets"),
        "Replacement AssetRegistry could not build its candidate snapshot.");
    const auto generationBeforeReplace = registry.CaptureSnapshot()->generation;
    const auto expectedReplacementCount = replacementSource.CaptureSnapshot()->assets.size();
    Require(registry.ReplaceContentsFrom(std::move(replacementSource)),
        "AssetRegistry content replacement failed while preserving instance mutexes.");
    const auto replacedSnapshot = registry.CaptureSnapshot();
    Require(replacedSnapshot->generation > generationBeforeReplace &&
        replacedSnapshot->assets.size() == expectedReplacementCount,
        "AssetRegistry replacement did not publish a new generation and complete asset set.");
    Require(replacementSource.GetAssets().empty(),
        "AssetRegistry replacement did not leave the moved-from source empty.");

    // Exercise the v7 on-disk contract independently of provider availability:
    // multiple audio/video streams must retain their own duration and technical fields.
    {
        std::ofstream index(root / L".gplatform-assets", std::ios::binary | std::ios::trunc);
        index << "# GPLATFORM_ASSET_INDEX 7\n"
            << std::quoted(registry.CaptureSnapshot()->registryNamespace.projectId.value) << '\n';
        index << std::quoted(std::string("Assets/nested/one-pixel.png")) << ' '
            << std::quoted(indexedImage->id) << ' '
            << static_cast<unsigned>(AssetType::Texture) << ' '
            << indexedImage->sizeBytes << ' ' << indexedImage->modifiedTime
            << " 0 1 1 0 0 0 0 " << std::quoted(std::string()) << ' '
            << std::quoted(std::string()) << " 1 0 " << std::quoted(std::string())
            << " 1 "
            << std::quoted(EncodeFixtureString("legacy")) << ' '
            << std::quoted(EncodeFixtureString(std::string("legacy") + '\n' + "value"))
            << " 4 7 "
            // Video stream 2: UHD/HDR-style metadata and its own duration.
            << "2 " << std::quoted(std::string("Video")) << ' '
            << std::quoted(std::string("H.265")) << " 1920 1080 30 1 0 0 0 "
            << "8000000 0 123456789 " << std::quoted(std::string("BT.2020")) << ' '
            << std::quoted(std::string("PQ")) << ' ' << std::quoted(std::string("BT.2020")) << ' '
            << std::quoted(std::string("Full")) << " 1 "
            // Audio stream 3: stereo AAC with a different duration and bitrate.
            << "3 " << std::quoted(std::string("Audio")) << ' '
            << std::quoted(std::string("AAC")) << " 0 0 0 0 48000 2 16 "
            << "192000 3 222222222 " << std::quoted(std::string()) << ' '
            << std::quoted(std::string()) << ' ' << std::quoted(std::string()) << ' '
            << std::quoted(std::string()) << " 0 "
            // Audio stream 4: 5.1 PCM, independent channel mask and duration.
            << "4 " << std::quoted(std::string("Audio")) << ' '
            << std::quoted(std::string("PCM")) << " 0 0 0 0 44100 6 24 "
            << "640000 63 333333333 " << std::quoted(std::string()) << ' '
            << std::quoted(std::string()) << ' ' << std::quoted(std::string()) << ' '
            << std::quoted(std::string()) << " 0 "
            // Video stream 5: distinct dimensions, codec and duration.
            << "5 " << std::quoted(std::string("Video")) << ' '
            << std::quoted(std::string("H.264")) << " 1280 720 25 1 0 0 0 "
            << "5000000 0 444444444 " << std::quoted(std::string("BT.709")) << ' '
            << std::quoted(std::string("BT.709")) << ' ' << std::quoted(std::string("BT.709")) << ' '
            << std::quoted(std::string("Limited")) << " 0 6 "
            << std::quoted(EncodeFixtureString("urn:gplatform:test")) << ' '
            << std::quoted(EncodeFixtureString("title")) << ' '
            << std::quoted(EncodeFixtureString("VT_LPWSTR")) << " 0 "
            << std::quoted(EncodeFixtureString(std::string("hello") + '\n' + "world")) << ' '
            << std::quoted(EncodeFixtureString(std::string("hello") + '\n' + "world")) << ' '
            << std::quoted(EncodeFixtureString("urn:gplatform:test")) << ' '
            << std::quoted(EncodeFixtureString("signed")) << ' '
            << std::quoted(EncodeFixtureString("VT_I8")) << " 1 -7 "
            << std::quoted(EncodeFixtureString("-7")) << ' '
            << std::quoted(EncodeFixtureString("urn:gplatform:test")) << ' '
            << std::quoted(EncodeFixtureString("unsigned")) << ' '
            << std::quoted(EncodeFixtureString("VT_UI8")) << " 2 42 "
            << std::quoted(EncodeFixtureString("42")) << ' '
            << std::quoted(EncodeFixtureString("urn:gplatform:test")) << ' '
            << std::quoted(EncodeFixtureString("ratio")) << ' '
            << std::quoted(EncodeFixtureString("VT_R8")) << " 3 1.2345678901234567 "
            << std::quoted(EncodeFixtureString("1.2345678901234567")) << ' '
            << std::quoted(EncodeFixtureString("urn:gplatform:test")) << ' '
            << std::quoted(EncodeFixtureString("enabled")) << ' '
            << std::quoted(EncodeFixtureString("VT_BOOL")) << " 4 1 "
            << std::quoted(EncodeFixtureString("true")) << ' '
            << std::quoted(EncodeFixtureString("urn:gplatform:test")) << ' '
            << std::quoted(EncodeFixtureString("profile")) << ' '
            << std::quoted(EncodeFixtureString("VT_VECTOR|VT_UI1")) << " 5 "
            << std::quoted(std::string("00ff")) << ' '
            << std::quoted(std::string()) << " 1 "
            << std::quoted(EncodeFixtureString("image.width")) << ' '
            << std::quoted(EncodeFixtureString("test.provider")) << ' '
            << std::quoted(EncodeFixtureString("urn:gplatform:test")) << ' '
            << std::quoted(EncodeFixtureString("width")) << ' '
            << std::quoted(EncodeFixtureString("42")) << ' '
            << std::quoted(EncodeFixtureString("42")) << ' '
            << std::quoted(EncodeFixtureString("pixels")) << " 0 0 0\n";
        Require(static_cast<bool>(index), "Could not write v7 typed metadata fixture.");
    }
    AssetRegistry typedReload;
    Require(typedReload.Scan(root, L"Assets"),
        "AssetRegistry could not load and rewrite the v7 typed metadata record.");
    const auto* typedRecord = typedReload.FindByPath(L"Assets/nested/one-pixel.png");
    Require(typedRecord && typedRecord->metadata.typedMetadataTags.size() == 6 &&
        typedRecord->metadata.metadataTags.size() == 1 &&
        typedRecord->metadata.metadataTags.front().second == "legacy\nvalue",
        "AssetRegistry did not preserve typed alternatives and line-safe legacy tag strings.");
    Require(typedRecord->metadata.streams.size() == 4 &&
        typedRecord->metadata.streams[0].streamIndex == 2 &&
        typedRecord->metadata.streams[0].majorType == "Video" &&
        typedRecord->metadata.streams[0].duration100ns == 123456789 &&
        typedRecord->metadata.streams[0].averageBitrate == 8000000 &&
        typedRecord->metadata.streams[0].colorPrimaries == "BT.2020" &&
        typedRecord->metadata.streams[0].transferFunction == "PQ" &&
        typedRecord->metadata.streams[0].hdrTransfer &&
        typedRecord->metadata.streams[1].streamIndex == 3 &&
        typedRecord->metadata.streams[1].duration100ns == 222222222 &&
        typedRecord->metadata.streams[1].sampleRate == 48000 &&
        typedRecord->metadata.streams[1].channels == 2 &&
        typedRecord->metadata.streams[1].averageBitrate == 192000 &&
        typedRecord->metadata.streams[1].channelMask == 3 &&
        typedRecord->metadata.streams[2].streamIndex == 4 &&
        typedRecord->metadata.streams[2].duration100ns == 333333333 &&
        typedRecord->metadata.streams[2].sampleRate == 44100 &&
        typedRecord->metadata.streams[2].channels == 6 &&
        typedRecord->metadata.streams[2].channelMask == 63 &&
        typedRecord->metadata.streams[3].streamIndex == 5 &&
        typedRecord->metadata.streams[3].duration100ns == 444444444 &&
        typedRecord->metadata.streams[3].width == 1280 &&
        typedRecord->metadata.streams[3].height == 720 &&
        !typedRecord->metadata.streams[3].hdrTransfer,
        "AssetRegistry v7 mixed stream durations or failed to preserve stream-specific audio/video fields.");
    const auto& typedValues = typedRecord->metadata.typedMetadataTags;
    Require(std::get<std::string>(typedValues[0].value) == "hello\nworld" &&
        std::get<std::int64_t>(typedValues[1].value) == -7 &&
        std::get<std::uint64_t>(typedValues[2].value) == 42 &&
        std::get<double>(typedValues[3].value) == 1.2345678901234567 &&
        std::get<bool>(typedValues[4].value) &&
        std::get<std::vector<std::uint8_t>>(typedValues[5].value) ==
            std::vector<std::uint8_t>({0x00, 0xff}),
        "AssetRegistry did not round-trip string, signed, unsigned, real, boolean and binary metadata values.");
    Require(typedRecord->metadata.fieldProvenance.size() == 1 &&
        typedRecord->metadata.fieldProvenance.front().providerId == "test.provider" &&
        typedRecord->metadata.fieldProvenance.front().fieldName == "image.width",
        "AssetRegistry did not preserve field-level provenance.");
    AssetRegistry secondTypedReload;
    Require(secondTypedReload.Scan(root, L"Assets"),
        "AssetRegistry could not reload its rewritten v7 metadata record.");
    const auto* secondTypedRecord = secondTypedReload.FindByPath(L"Assets/nested/one-pixel.png");
    Require(secondTypedRecord && secondTypedRecord->metadata.typedMetadataTags.size() == 6 &&
        std::get<std::uint64_t>(secondTypedRecord->metadata.typedMetadataTags[2].value) == 42 &&
        secondTypedRecord->metadata.fieldProvenance.size() == 1 &&
        secondTypedRecord->metadata.streams.size() == 4 &&
        secondTypedRecord->metadata.streams[0].duration100ns == 123456789 &&
        secondTypedRecord->metadata.streams[1].duration100ns == 222222222 &&
        secondTypedRecord->metadata.streams[2].duration100ns == 333333333 &&
        secondTypedRecord->metadata.streams[3].duration100ns == 444444444,
        "Typed metadata, provenance and independent stream durations were not stable across repeated registry serialization.");
    // A v6 record contains typed metadata/provenance but only the legacy
    // stream prefix. It must load without consuming v7's stream extension.
    {
        std::ofstream index(root / L".gplatform-assets", std::ios::binary | std::ios::trunc);
        index << "# GPLATFORM_ASSET_INDEX 6\n"
            << std::quoted(secondTypedReload.CaptureSnapshot()->registryNamespace.projectId.value) << '\n';
        index << std::quoted(std::string("Assets/nested/one-pixel.png")) << ' '
            << std::quoted(secondTypedRecord->id) << ' '
            << static_cast<unsigned>(AssetType::Texture) << ' '
            << secondTypedRecord->sizeBytes << ' ' << secondTypedRecord->modifiedTime << ' '
            << secondTypedRecord->metadata.duration100ns << ' '
            << secondTypedRecord->metadata.width << ' ' << secondTypedRecord->metadata.height << ' '
            << secondTypedRecord->metadata.frameRateNumerator << ' '
            << secondTypedRecord->metadata.frameRateDenominator << ' '
            << secondTypedRecord->metadata.audioSampleRate << ' '
            << secondTypedRecord->metadata.audioChannels << ' '
            << secondTypedRecord->metadata.audioBitsPerSample << ' '
            << std::quoted(secondTypedRecord->metadata.videoCodec) << ' '
            << std::quoted(secondTypedRecord->metadata.audioCodec) << ' '
            << (secondTypedRecord->metadata.imageMetadataAvailable ? 1 : 0) << ' '
            << (secondTypedRecord->metadata.mediaMetadataAvailable ? 1 : 0) << ' '
            << std::quoted(secondTypedRecord->metadata.sha256) << " 0 1 "
            << "9 " << std::quoted(std::string("Video")) << ' '
            << std::quoted(std::string("LegacyCodec")) << " 640 360 24 1 0 0 0 "
            << "0 1 "
            << std::quoted(EncodeFixtureString("compatibility")) << ' '
            << std::quoted(EncodeFixtureString("test.provider")) << ' '
            << std::quoted(EncodeFixtureString("urn:gplatform:test")) << ' '
            << std::quoted(EncodeFixtureString("legacy")) << ' '
            << std::quoted(EncodeFixtureString("present")) << ' '
            << std::quoted(EncodeFixtureString("present")) << ' '
            << std::quoted(EncodeFixtureString("none")) << " 0 0 0\n";
        Require(static_cast<bool>(index), "Could not write legacy v6 stream fixture.");
    }
    AssetRegistry legacyV6Reload;
    Require(legacyV6Reload.Scan(root, L"Assets"),
        "AssetRegistry must read v6 records without v7 stream extensions.");
    const auto* legacyV6Record = legacyV6Reload.FindByPath(L"Assets/nested/one-pixel.png");
    Require(legacyV6Record && legacyV6Record->metadata.streams.size() == 1 &&
        legacyV6Record->metadata.streams.front().streamIndex == 9 &&
        legacyV6Record->metadata.streams.front().codec == "LegacyCodec" &&
        legacyV6Record->metadata.streams.front().duration100ns == 0 &&
        legacyV6Record->metadata.streams.front().averageBitrate == 0,
        "v6 stream records must load with safe defaults for fields introduced in v7.");

    // A v5 record has no typed-tag/provenance suffix. It must still load,
    // then re-extract because it has no provenance, and be rewritten as v7.
    {
        std::ofstream index(root / L".gplatform-assets", std::ios::binary | std::ios::trunc);
        index << "# GPLATFORM_ASSET_INDEX 5\n"
            << std::quoted(secondTypedReload.CaptureSnapshot()->registryNamespace.projectId.value) << '\n';
        index << std::quoted(std::string("Assets/nested/one-pixel.png")) << ' '
            << std::quoted(secondTypedRecord->id) << ' '
            << static_cast<unsigned>(AssetType::Texture) << ' '
            << secondTypedRecord->sizeBytes << ' ' << secondTypedRecord->modifiedTime << ' '
            << secondTypedRecord->metadata.duration100ns << ' '
            << secondTypedRecord->metadata.width << ' ' << secondTypedRecord->metadata.height << ' '
            << secondTypedRecord->metadata.frameRateNumerator << ' '
            << secondTypedRecord->metadata.frameRateDenominator << ' '
            << secondTypedRecord->metadata.audioSampleRate << ' '
            << secondTypedRecord->metadata.audioChannels << ' '
            << secondTypedRecord->metadata.audioBitsPerSample << ' '
            << std::quoted(secondTypedRecord->metadata.videoCodec) << ' '
            << std::quoted(secondTypedRecord->metadata.audioCodec) << ' '
            << (secondTypedRecord->metadata.imageMetadataAvailable ? 1 : 0) << ' '
            << (secondTypedRecord->metadata.mediaMetadataAvailable ? 1 : 0) << ' '
            << std::quoted(secondTypedRecord->metadata.sha256) << " 0 0\n";
        Require(static_cast<bool>(index), "Could not write legacy v5 metadata fixture.");
    }
    AssetRegistry legacyV5Reload;
    Require(legacyV5Reload.Scan(root, L"Assets"),
        "AssetRegistry must continue to load and migrate a v5 metadata index.");
    const auto* migratedV5Record = legacyV5Reload.FindByPath(L"Assets/nested/one-pixel.png");
    Require(migratedV5Record && !migratedV5Record->metadata.fieldProvenance.empty(),
        "A v5 record without provenance must be re-extracted during migration.");
    {
        std::ifstream index(root / L".gplatform-assets", std::ios::binary);
        std::string header;
        Require(std::getline(index, header) && header == "# GPLATFORM_ASSET_INDEX 7",
            "A successfully migrated v5 index must be rewritten using v7.");
    }

    const auto* indexed = legacyV5Reload.FindByPath(L"Assets/nested/asset.bin");
    Require(indexed != nullptr, "Asset under the configured root was not indexed.");
    const std::string stableId = indexed->id;

    Require(!registry.Scan(root, L"../outside"),
        "AssetRegistry accepted an asset directory that escapes the project root.");
    Require(!registry.Scan(root, root / L"Assets"),
        "AssetRegistry accepted an absolute asset directory.");

    const auto symlinkPath = root / L"Assets" / L"linked-outside.bin";
    std::filesystem::create_symlink(outsidePath, symlinkPath, error);
    if (!error)
    {
        Require(registry.Scan(root, L"Assets"),
            "A symlink inside the asset root caused an otherwise valid scan to fail.");
        Require(registry.FindByPath(L"Assets/linked-outside.bin") == nullptr,
            "AssetRegistry indexed a symlink that points outside the asset root.");
    }
    error.clear();

    // Tombstones preserve identity across deletion and restoration.
    std::filesystem::remove(assetPath, error);
    Require(!error && registry.Scan(root, L"Assets"),
        "Could not persist the removed asset tombstone.");
    WriteFile(assetPath, "stable asset bytes");
    Require(registry.Scan(root, L"Assets"),
        "Could not restore and rescan the tombstoned asset.");
    const auto* restored = registry.FindByPath(L"Assets/nested/asset.bin");
    Require(restored && restored->id == stableId,
        "Restoring an asset at its original path did not preserve its GUID.");

    // Snapshot indexes must remain coherent across repeated reindexing and
    // path lookups must follow Windows' case-insensitive asset-path semantics.
    const auto initialSnapshot = registry.CaptureSnapshot();
    Require(initialSnapshot && initialSnapshot->assets.size() == initialSnapshot->byId.size() &&
        initialSnapshot->assets.size() == initialSnapshot->byPath.size(),
        "Registry snapshot indexes do not cover every discovered asset exactly once.");
    const auto* caseInsensitiveLookup = registry.FindByPath(L"assets/NESTED/ASSET.BIN");
    Require(caseInsensitiveLookup && caseInsensitiveLookup->id == stableId,
        "Asset path reindexing did not normalize path identity consistently.");
    std::string uppercaseId = stableId;
    for (auto& character : uppercaseId)
        if (character >= 'a' && character <= 'f') character = static_cast<char>(character - 'a' + 'A');
    const auto* caseInsensitiveIdLookup = registry.FindById(uppercaseId);
    Require(caseInsensitiveIdLookup && caseInsensitiveIdLookup->id == stableId,
        "GUID lookup treated hexadecimal letter casing as a different asset identity.");
    const auto duplicateAssetPath = root / L"Assets" / L"nested" / L"asset-copy.bin";
    WriteFile(duplicateAssetPath, "stable asset bytes");
    Require(registry.Scan(root, L"Assets"),
        "Registry failed to reindex a second asset with identical content.");
    const auto duplicates = registry.FindDuplicatesBySha256(stableId);
    Require(duplicates.size() == 1 &&
        duplicates.front().relativePath.filename() == L"asset-copy.bin",
        "SHA-256 duplicate lookup did not use the rebuilt snapshot index.");
    const auto digestSnapshot = registry.CaptureSnapshot();
    const auto* selectedAsset = digestSnapshot->FindById(stableId);
    Require(selectedAsset != nullptr, "Could not resolve selected asset for digest normalization test.");
    std::string uppercaseDigest = selectedAsset->metadata.sha256;
    for (auto& character : uppercaseDigest)
        if (character >= 'a' && character <= 'f') character = static_cast<char>(character - 'a' + 'A');
    const auto* digestMatches = digestSnapshot->FindBySha256(uppercaseDigest);
    Require(digestMatches && digestMatches->size() == 2,
        "SHA-256 lookup did not normalize hexadecimal casing.");
    const auto reindexedSnapshot = registry.CaptureSnapshot();
    Require(reindexedSnapshot && reindexedSnapshot->assets.size() == reindexedSnapshot->byId.size() &&
        reindexedSnapshot->assets.size() == reindexedSnapshot->byPath.size() &&
        reindexedSnapshot->FindById(stableId) &&
        reindexedSnapshot->FindByPath(L"Assets/nested/asset.bin"),
        "A repeated scan published inconsistent ID/path indexes.");

    // Concurrent scans from both the same registry and independent registry
    // instances must serialize their durable index updates. Readers only use
    // immutable snapshots while the writer generations are being replaced.
    AssetRegistry concurrentRegistry;
    std::atomic<bool> concurrentFailure{ false };
    std::vector<std::thread> workers;
    for (int worker = 0; worker < 4; ++worker)
    {
        workers.emplace_back([&, worker]
        {
            try
            {
                for (int iteration = 0; iteration < 4; ++iteration)
                {
                    AssetRegistry& target = (worker % 2 == 0) ? registry : concurrentRegistry;
                    if (!target.Scan(root, L"Assets"))
                    {
                        concurrentFailure.store(true);
                        return;
                    }
                    const auto view = target.CaptureSnapshot();
                    if (!view || view->assets.size() != view->byId.size() ||
                        view->assets.size() != view->byPath.size() ||
                        !view->FindById(stableId) ||
                        target.QueryAssets({}).empty())
                    {
                        concurrentFailure.store(true);
                        return;
                    }
                    const auto* legacyLookup = target.FindById(stableId);
                    if (!legacyLookup || legacyLookup->id != stableId)
                    {
                        concurrentFailure.store(true);
                        return;
                    }
                }
            }
            catch (...) { concurrentFailure.store(true); }
        });
    }
    for (auto& worker : workers) worker.join();
    Require(!concurrentFailure.load(),
        "Concurrent registry scans/readers observed a torn generation or lost identity.");

    // Duplicate persisted GUIDs are an identity collision, not a recoverable
    // overwrite. Reject the complete index and retain the last published view.
    std::string validIndex;
    {
        std::ifstream input(root / L".gplatform-assets", std::ios::binary);
        validIndex.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
        Require(!validIndex.empty(), "Could not capture a valid index for collision recovery.");
    }
    const auto beforeCollision = registry.CaptureSnapshot();
    const std::string collidingId = "abcdefab-cdef-4abc-8def-abcdefabcdef";
    const std::string collidingIdUpper = "ABCDEFAB-CDEF-4ABC-8DEF-ABCDEFABCDEF";
    {
        std::ofstream index(root / L".gplatform-assets", std::ios::binary | std::ios::trunc);
        index << "# GPLATFORM_ASSET_INDEX 7\n"
            << std::quoted(beforeCollision->registryNamespace.projectId.value) << '\n';
        const auto writeRecord = [&](const char* pathValue, const std::string& recordId)
        {
            index << std::quoted(std::string(pathValue)) << ' ' << std::quoted(recordId)
                << " 0 1 1 0 0 0 0 0 0 0 0 \"\" \"\" 0 0 \"\" 0 0 0 0\n";
        };
        writeRecord("Assets/collision-a.bin", collidingId);
        writeRecord("Assets/collision-b.bin", collidingIdUpper);
        Require(static_cast<bool>(index), "Could not write duplicate-identity fixture.");
    }
    Require(!registry.Scan(root, L"Assets"),
        "AssetRegistry silently accepted two paths claiming the same persistent GUID.");
    const auto afterCollision = registry.CaptureSnapshot();
    Require(afterCollision->generation == beforeCollision->generation &&
        afterCollision->assets.size() == beforeCollision->assets.size() &&
        afterCollision->FindById(stableId),
        "A rejected identity collision replaced the last known-good in-memory generation.");
    {
        std::ofstream index(root / L".gplatform-assets", std::ios::binary | std::ios::trunc);
        index.write(validIndex.data(), static_cast<std::streamsize>(validIndex.size()));
        Require(static_cast<bool>(index), "Could not restore the last known-good index fixture.");
    }
    const auto staleTemporary = root / L".gplatform-assets.interrupted.tmp";
    WriteFile(staleTemporary, "partial transaction that must never be loaded");
    Require(registry.Scan(root, L"Assets") &&
        registry.FindById(stableId) != nullptr,
        "Registry did not recover from an interrupted temporary index write.");
    {
        std::ifstream index(root / L".gplatform-assets", std::ios::binary);
        std::string header;
        Require(std::getline(index, header) && header == "# GPLATFORM_ASSET_INDEX 7",
            "Recovery did not retain the last valid atomic index image.");
    }

    // Truncated v7 metadata must not be accepted as a partial record or
    // replace the last published snapshot with silently defaulted metadata.
    const auto beforeTruncation = registry.CaptureSnapshot();
    {
        std::ofstream index(root / L".gplatform-assets", std::ios::binary | std::ios::trunc);
        index << "# GPLATFORM_ASSET_INDEX 7\n"
            << std::quoted(beforeTruncation->registryNamespace.projectId.value) << '\n'
            << std::quoted(std::string("Assets/truncated.bin")) << ' '
            << std::quoted(stableId) << " 0 1 1 0 0\n";
        Require(static_cast<bool>(index), "Could not write truncated metadata fixture.");
    }
    Require(!registry.Scan(root, L"Assets") &&
        registry.CaptureSnapshot()->generation == beforeTruncation->generation,
        "A truncated metadata tail was accepted or published over the last good snapshot.");

    // Distinct GUIDs may not claim the same normalized persistent path.
    {
        std::ofstream index(root / L".gplatform-assets", std::ios::binary | std::ios::trunc);
        index << "# GPLATFORM_ASSET_INDEX 7\n"
            << std::quoted(beforeTruncation->registryNamespace.projectId.value) << '\n';
        const auto writePathRecord = [&](const std::string& id)
        {
            index << std::quoted(std::string("Assets/path-collision.bin")) << ' '
                << std::quoted(id) << " 0 1 1 0 0 0 0 0 0 0 0 \"\" \"\" 0 0 \"\" 0 0 0 0\n";
        };
        writePathRecord(stableId);
        writePathRecord("00000000-0000-4000-8000-000000000002");
        Require(static_cast<bool>(index), "Could not write duplicate-path fixture.");
    }
    Require(!registry.Scan(root, L"Assets") &&
        registry.CaptureSnapshot()->generation == beforeTruncation->generation,
        "AssetRegistry accepted duplicate persisted paths or discarded its last good snapshot.");
    {
        std::ofstream index(root / L".gplatform-assets", std::ios::binary | std::ios::trunc);
        index.write(validIndex.data(), static_cast<std::streamsize>(validIndex.size()));
        Require(static_cast<bool>(index), "Could not restore the valid index after collision tests.");
    }
    Require(registry.Scan(root, L"Assets"),
        "Registry failed to recover after rejecting malformed and colliding index records.");

    const auto generationBeforeClear = registry.CaptureSnapshot()->generation;
    registry.Clear();
    Require(registry.GetAssets().empty() && registry.CaptureSnapshot()->generation > generationBeforeClear,
        "Clear did not publish an empty, generation-advanced registry state.");
    Require(registry.Scan(root, L"Assets") && registry.FindById(stableId) != nullptr,
        "Registry could not recover persistent identities after Clear and rescan.");

    // A persisted relative path is untrusted input. A traversal record must
    // invalidate the index rather than being accepted as a tombstone.
    const auto snapshot = registry.CaptureSnapshot();
    Require(snapshot && snapshot->registryNamespace.IsValid(),
        "Registry did not publish a valid project namespace.");
    {
        std::ofstream index(root / L".gplatform-assets", std::ios::binary | std::ios::trunc);
        index << "# GPLATFORM_ASSET_INDEX 5\n"
            << std::quoted(snapshot->registryNamespace.projectId.value) << '\n'
            << std::quoted(std::string("../outside.bin")) << ' '
            << std::quoted(std::string("00000000-0000-4000-8000-000000000001"))
            << " 0 1 1\n";
        Require(static_cast<bool>(index), "Could not write malicious index fixture.");
    }
    AssetRegistry rejectedIndex;
    Require(!rejectedIndex.Scan(root, L"Assets"),
        "AssetRegistry accepted a persisted path that escapes the configured asset root.");

    std::filesystem::remove_all(root, error);
    std::filesystem::remove(outsidePath, error);
    return 0;
}
