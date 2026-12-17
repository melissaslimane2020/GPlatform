#include "GPlatform/Project/AssetRegistry.hpp"

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <stdexcept>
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

    AssetRegistry registry;
    Require(registry.Scan(root, L"Assets"), "Valid asset root was rejected.");
    const auto* indexed = registry.FindByPath(L"Assets/nested/asset.bin");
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
