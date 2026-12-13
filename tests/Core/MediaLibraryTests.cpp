#include "GPlatform/Project/AssetRegistry.hpp"
#include "GPlatform/Project/MediaLibraryService.hpp"
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <stdexcept>

namespace
{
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
    Require(importedDuplicates.empty());
    Require(importedDuplicates.front().relativePath.filename() == external.filename());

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
    return 0;
}
