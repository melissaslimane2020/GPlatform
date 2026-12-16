#include "GPlatform/Project/AssetRegistry.hpp"
#include "GPlatform/Project/MediaLibraryService.hpp"
#include "GPlatform/Project/MediaProcessingService.hpp"
#include <filesystem>
#include <chrono>
#include <cstdint>
#include <thread>
#include <fstream>
#include <iomanip>
#include <stdexcept>

namespace
{
    void WriteU16(std::ofstream& stream, std::uint16_t value)
    {
        const char bytes[]{static_cast<char>(value & 0xff), static_cast<char>((value >> 8) & 0xff)};
        stream.write(bytes, sizeof(bytes));
    }

    void WriteU32(std::ofstream& stream, std::uint32_t value)
    {
        const char bytes[]{static_cast<char>(value & 0xff), static_cast<char>((value >> 8) & 0xff),
            static_cast<char>((value >> 16) & 0xff), static_cast<char>((value >> 24) & 0xff)};
        stream.write(bytes, sizeof(bytes));
    }

    bool CreateWaveFile(const std::filesystem::path& path)
    {
        constexpr std::uint32_t sampleRate = 48000;
        constexpr std::uint16_t channels = 2;
        constexpr std::uint16_t bits = 16;
        constexpr std::uint32_t frames = sampleRate;
        constexpr std::uint32_t dataBytes = frames * channels * (bits / 8);
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        if (!stream) return false;
        stream.write("RIFF", 4); WriteU32(stream, 36 + dataBytes); stream.write("WAVE", 4);
        stream.write("fmt ", 4); WriteU32(stream, 16); WriteU16(stream, 1); WriteU16(stream, channels);
        WriteU32(stream, sampleRate); WriteU32(stream, sampleRate * channels * (bits / 8));
        WriteU16(stream, channels * (bits / 8)); WriteU16(stream, bits);
        stream.write("data", 4); WriteU32(stream, dataBytes);
        for (std::uint32_t frame = 0; frame < frames; ++frame)
        {
            const auto value = static_cast<std::int16_t>((frame % 200 < 100) ? 12000 : -12000);
            WriteU16(stream, static_cast<std::uint16_t>(value));
            WriteU16(stream, static_cast<std::uint16_t>(value / 2));
        }
        return static_cast<bool>(stream);
    }

    void Require(bool condition)
    {
        if (!condition) throw std::runtime_error("Media library regression test failed.");
    }
}

int main()
{
    using namespace GPlatform::Project;
    const auto root = std::filesystem::temp_directory_path() / L"gplatform-media-library-tests";
    std::error_code error;
    std::filesystem::remove_all(root, error);
    std::filesystem::create_directories(root / L"Assets", error);
    Require(!error);
    const auto external = root.parent_path() / L"gplatform-media-library-source.bin";
    {
        std::ofstream stream(external, std::ios::binary | std::ios::trunc);
        stream << "media-library-test";
        Require(static_cast<bool>(stream));
    }

    // A pre-versioned registry must be read without losing its original GUID.
    const auto legacyAsset = root / L"Assets" / L"legacy.bin";
    {
        std::ofstream asset(legacyAsset, std::ios::binary | std::ios::trunc);
        asset << "legacy";
        Require(static_cast<bool>(asset));
    }
    const auto metadataAsset = root / L"Assets" / L"metadata.bin";
    {
        std::ofstream asset(metadataAsset, std::ios::binary | std::ios::trunc);
        asset << "metadata";
        Require(static_cast<bool>(asset));
    }
    const auto metadataTime = std::filesystem::file_time_type(std::filesystem::file_time_type::duration(23456));
    std::filesystem::last_write_time(metadataAsset, metadataTime, error);
    Require(!error);
    {
        std::ofstream index(root / L".gplatform-assets", std::ios::binary | std::ios::trunc);
        index << std::quoted(std::string("Assets/legacy.bin")) << ' '
            << std::quoted(std::string("legacy-guid-preserved")) << " 0 6 12345\n";
        index << std::quoted(std::string("Assets/metadata.bin")) << ' '
            << std::quoted(std::string("metadata-guid-preserved")) << " 0 8 23456 "
            << "0 0 0 0 0 0 0 0 \"\" \"\" 0 1 "
            << std::quoted(std::string(64, 'a')) << " 2 "
            << std::quoted(std::string("EXIF.DateTimeOriginal")) << ' ' << std::quoted(std::string("2026:12:13 10:00:00")) << ' '
            << std::quoted(std::string("ICC.ProfileBytes")) << ' ' << std::quoted(std::string("128"))
            << " 1 0 \"Video\" \"H.264\" 1920 1080 30 1 0 0 0\n";
        Require(static_cast<bool>(index));
    }

    AssetRegistry registry;
    Require(registry.Scan(root, L"Assets"));
    const auto* migratedLegacy = registry.FindByPath(std::filesystem::path(L"Assets") / L"legacy.bin");
    Require(migratedLegacy != nullptr && migratedLegacy->id == "legacy-guid-preserved");
    const auto* metadataRecord = registry.FindById("metadata-guid-preserved");
    Require(metadataRecord != nullptr);
    Require(metadataRecord->metadata.metadataTags.size() == 2);
    Require(metadataRecord->metadata.metadataTags[0].first == "EXIF.DateTimeOriginal");
    Require(metadataRecord->metadata.streams.size() == 1);
    Require(metadataRecord->metadata.streams[0].majorType == "Video");
    Require(metadataRecord->metadata.streams[0].width == 1920);
    {
        std::ifstream index(root / L".gplatform-assets", std::ios::binary);
        std::string header;
        std::getline(index, header);
        Require(header == "# GPLATFORM_ASSET_INDEX 4");
    }
    AssetQuery nameQuery;
    nameQuery.searchText = "LEGACY.BIN";
    const auto matchingAssets = registry.QueryAssets(nameQuery);
    Require(matchingAssets.size() == 1);
    Require(matchingAssets.front().id == "legacy-guid-preserved");

    AssetQuery sizeQuery;
    sizeQuery.sortBy = AssetSortField::Size;
    sizeQuery.descending = true;
    const auto sizeSortedAssets = registry.QueryAssets(sizeQuery);
    Require(sizeSortedAssets.size() == registry.GetAssets().size());
    for (std::size_t i = 1; i < sizeSortedAssets.size(); ++i)
        Require(sizeSortedAssets[i - 1].sizeBytes >= sizeSortedAssets[i].sizeBytes);

    MediaLibraryService library(root, L"Assets", registry);

    const auto imported = library.Import(external);
    Require(imported.success && std::filesystem::is_regular_file(imported.path));
    const auto* importedRecord = registry.FindByPath(std::filesystem::path(L"Assets") / external.filename());
    Require(importedRecord != nullptr);
    Require(importedRecord->metadata.sha256 == "1f86ced87b54652734e7813f54f961a56d3ff2cf65aeece3166b256b9e5cde65");
    const auto originalId = importedRecord->id;
    const auto originalDigest = importedRecord->metadata.sha256;
    const auto importedDuplicates = registry.FindDuplicatesBySha256(originalId);
    // The first import has no other asset with the same digest.
    Require(importedDuplicates.empty());

    const auto waveformSource = root.parent_path() / L"gplatform-media-waveform-source.wav";
    Require(CreateWaveFile(waveformSource));
    const auto waveformImport = library.Import(waveformSource);
    Require(waveformImport.success);
    const auto* waveformAsset = registry.FindByPath(waveformImport.path.lexically_relative(root));
    Require(waveformAsset != nullptr && waveformAsset->type == AssetType::Audio);

    MediaProcessingService processing;
    Require(processing.Start(root, L"Assets", 1));
    const auto waveformJob = processing.Enqueue(*waveformAsset);
    Require(waveformJob != 0);
    MediaProcessingSnapshot waveformResult;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < deadline)
    {
        Require(processing.GetSnapshot(waveformJob, waveformResult));
        if (waveformResult.state != MediaJobState::Queued &&
            waveformResult.state != MediaJobState::Running) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    Require(waveformResult.state == MediaJobState::Completed);
    Require(waveformResult.waveformPath.extension() == L".bin");
    Require(std::filesystem::is_regular_file(waveformResult.waveformPath));
    Require(waveformResult.waveformPeaks.size() == 512);
    Require(waveformResult.waveformPeaks.front() > 0.3f);
    Require(waveformResult.waveformRms.size() == 512);
    Require(waveformResult.waveformRms.front() > 0.2f);
    Require(waveformResult.waveformRms.front() < waveformResult.waveformPeaks.front());
    {
        std::ifstream waveformFile(waveformResult.waveformPath, std::ios::binary);
        char formatMagic[sizeof("GPLATFORM_WAVEFORM_2")]{};
        waveformFile.read(formatMagic, sizeof(formatMagic));
        Require(std::string(formatMagic) == "GPLATFORM_WAVEFORM_2");
        std::uint32_t sampleRate = 0, count = 0;
        std::uint16_t channels = 0;
        std::uint64_t duration100ns = 0;
        waveformFile.read(reinterpret_cast<char*>(&sampleRate), sizeof(sampleRate));
        waveformFile.read(reinterpret_cast<char*>(&channels), sizeof(channels));
        waveformFile.read(reinterpret_cast<char*>(&duration100ns), sizeof(duration100ns));
        waveformFile.read(reinterpret_cast<char*>(&count), sizeof(count));
        Require(sampleRate == 48000 && channels == 2 && duration100ns == 10000000 && count == 512);
        std::vector<float> persistedPeaks(count), persistedRms(count);
        waveformFile.read(reinterpret_cast<char*>(persistedPeaks.data()),
            static_cast<std::streamsize>(persistedPeaks.size() * sizeof(float)));
        waveformFile.read(reinterpret_cast<char*>(persistedRms.data()),
            static_cast<std::streamsize>(persistedRms.size() * sizeof(float)));
        Require(static_cast<bool>(waveformFile));
        Require(persistedPeaks.front() == waveformResult.waveformPeaks.front());
        Require(persistedRms.front() == waveformResult.waveformRms.front());
    }
    processing.Shutdown();

    const auto duplicateImport = library.Import(external);
    Require(duplicateImport.success && duplicateImport.path != imported.path);
    const auto* duplicateRecord = registry.FindByPath(duplicateImport.path.lexically_relative(root));
    Require(duplicateRecord != nullptr && duplicateRecord->metadata.sha256 == originalDigest);
    Require(registry.FindDuplicatesBySha256(originalId).size() == 1);

    const auto renamed = library.Rename(originalId, L"renamed.bin");
    Require(renamed.success && std::filesystem::is_regular_file(renamed.path));
    const auto* renamedRecord = registry.FindByPath(std::filesystem::path(L"Assets") / L"renamed.bin");
    Require(renamedRecord != nullptr);
    const auto renamedId = renamedRecord->id;
    Require(!library.Rename(renamedId, L"renamed.bin").success);

    const auto copied = library.Copy(renamedId, L"Assets");
    Require(copied.success && std::filesystem::is_regular_file(copied.path));
    Require(copied.path.filename() != renamed.path.filename());

    std::filesystem::create_directories(root / L"Assets" / L"Archive", error);
    Require(!error);
    const auto moved = library.Move(renamedId, std::filesystem::path(L"Assets") / L"Archive");
    Require(moved.success && std::filesystem::is_regular_file(moved.path));
    const auto* movedRecord = registry.FindByPath(std::filesystem::path(L"Assets") / L"Archive" / L"renamed.bin");
    Require(movedRecord != nullptr);
    const auto movedId = movedRecord->id;

    const auto trashed = library.Trash(movedId);
    Require(trashed.success && !std::filesystem::exists(moved.path));

    // Trash discovery is reconstructed from the persisted manifest, not session state.
    MediaLibraryService reopenedLibrary(root, L"Assets", registry);
    std::string trashError;
    const auto trashEntries = reopenedLibrary.ListTrash(trashError);
    Require(trashError.empty() && trashEntries.size() == 1);
    Require(trashEntries.front().assetId == movedId);
    Require(trashEntries.front().originalRelativePath ==
        (std::filesystem::path(L"Assets") / L"Archive" / L"renamed.bin"));
    Require(std::filesystem::is_regular_file(trashEntries.front().trashedPath));

    const auto restored = reopenedLibrary.Restore(movedId);
    Require(restored.success && std::filesystem::is_regular_file(restored.path));

    const auto* restoredRecord = registry.FindByPath(std::filesystem::path(L"Assets") / L"Archive" / L"renamed.bin");
    Require(restoredRecord != nullptr && restoredRecord->id == movedId);

    std::filesystem::remove_all(root, error);
    std::filesystem::remove(external, error);
    std::filesystem::remove(waveformSource, error);
    return 0;
}
