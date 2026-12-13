#include "GPlatform/Project/AssetRegistry.hpp"
#include "GPlatform/Project/MediaLibraryService.hpp"
#include <filesystem>
#include <fstream>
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

    AssetRegistry registry;
    Require(registry.Scan(root, L"Assets"));
    MediaLibraryService library(root, L"Assets", registry);

    const auto imported = library.Import(external);
    Require(imported.success && std::filesystem::is_regular_file(imported.path));
    const auto* importedRecord = registry.FindByPath(std::filesystem::path(L"Assets") / external.filename());
    Require(importedRecord != nullptr);
    const auto originalId = importedRecord->id;

    const auto duplicateImport = library.Import(external);
    Require(duplicateImport.success && duplicateImport.path != imported.path);

    const auto renamed = library.Rename(originalId, L"renamed.bin");
    Require(renamed.success && std::filesystem::is_regular_file(renamed.path));
    Require(!library.Rename(originalId, L"renamed.bin").success);

    const auto copied = library.Copy(originalId, L"Assets");
    Require(copied.success && std::filesystem::is_regular_file(copied.path));
    Require(copied.path.filename() != renamed.path.filename());

    std::filesystem::create_directories(root / L"Assets" / L"Archive", error);
    Require(!error);
    const auto moved = library.Move(originalId, std::filesystem::path(L"Assets") / L"Archive");
    Require(moved.success && std::filesystem::is_regular_file(moved.path));

    const auto trashed = library.Trash(originalId);
    Require(trashed.success && !std::filesystem::exists(moved.path));
    Require(!library.Restore(originalId).success == false);
    const auto restored = library.Restore(originalId);
    Require(restored.success && std::filesystem::is_regular_file(restored.path));

    const auto* restoredRecord = registry.FindByPath(std::filesystem::path(L"Assets") / L"Archive" / L"renamed.bin");
    Require(restoredRecord != nullptr);

    std::filesystem::remove_all(root, error);
    std::filesystem::remove(external, error);
    return 0;
}
