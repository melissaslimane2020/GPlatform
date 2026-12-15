#include "GPlatform/Project/AssetReferenceResolver.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace
{
    void Require(bool value) { if (!value) std::abort(); }

    void Write(const std::filesystem::path& path, const std::string& value)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        Require(static_cast<bool>(file));
        file.write(value.data(), static_cast<std::streamsize>(value.size()));
        Require(static_cast<bool>(file));
    }
}

int main()
{
    using namespace GPlatform::Project;
    const auto root = std::filesystem::temp_directory_path() / "gplatform-asset-reference-resolution";
    std::error_code cleanup;
    std::filesystem::remove_all(root, cleanup);
    std::filesystem::create_directories(root / "Assets");

    Write(root / "Assets" / "soldier.bin", "stable-asset-payload");
    AssetRegistry registry;
    Require(registry.Scan(root, "Assets"));
    Require(registry.GetAssets().size() == 1);
    const auto original = registry.GetAssets().front();

    AssetReferenceResolver resolver(registry, root, "Assets");
    AssetReference direct{original.id, original.type, original.relativePath, original.metadata.sha256};
    auto resolved = resolver.Resolve(direct);
    Require(resolved.status == AssetReferenceStatus::ResolvedByGuid);
    Require(resolved.IsResolved() && resolved.asset.id == original.id);

    // A moved/renamed asset receives a new path identity on scan. Its verified
    // digest safely recovers the stale reference without relying on its filename.
    std::filesystem::rename(root / "Assets" / "soldier.bin", root / "Assets" / "infantry.bin");
    Require(registry.Scan(root, "Assets"));
    AssetReference stale{original.id, original.type, original.relativePath, original.metadata.sha256};
    resolved = resolver.Resolve(stale);
    Require(resolved.status == AssetReferenceStatus::RecoveredByContent);
    Require(resolved.asset.relativePath == std::filesystem::path("Assets/infantry.bin"));
    Require(resolver.ResolveAndRebind(stale));
    Require(stale.assetGuid == resolved.asset.id);
    Require(stale.lastKnownRelativePath == resolved.asset.relativePath);
    Require(stale.contentSha256 == original.metadata.sha256);

    // Content identity alone is not enough to choose between duplicate files.
    Write(root / "Assets" / "infantry-copy.bin", "stable-asset-payload");
    Require(registry.Scan(root, "Assets"));
    AssetReference ambiguous{ "deleted-guid", AssetType::Unknown, "Assets/missing.bin", original.metadata.sha256 };
    resolved = resolver.Resolve(ambiguous);
    Require(resolved.status == AssetReferenceStatus::Ambiguous);
    Require(resolved.candidateCount == 2);
    const auto unchangedGuid = ambiguous.assetGuid;
    Require(!resolver.ResolveAndRebind(ambiguous));
    Require(ambiguous.assetGuid == unchangedGuid);

    // A known digest cannot be rebound to an asset of the wrong declared type.
    AssetReference wrongType{"missing", AssetType::Texture, {}, original.metadata.sha256};
    resolved = resolver.Resolve(wrongType);
    Require(resolved.status == AssetReferenceStatus::Missing);

    // Traversal and absolute paths are rejected before registry lookup.
    AssetReference unsafe{"", AssetType::Unknown, "../outside.bin", {}};
    Require(resolver.Resolve(unsafe).status == AssetReferenceStatus::UnsafePath);
    unsafe.lastKnownRelativePath = root / "outside.bin";
    Require(resolver.Resolve(unsafe).status == AssetReferenceStatus::UnsafePath);

    // Batch validation reports one result per input without mutating references.
    const std::vector<AssetReference> batch{direct, ambiguous, unsafe};
    const auto batchResults = resolver.Validate(batch);
    Require(batchResults.size() == batch.size());
    Require(batchResults[0].IsResolved());
    Require(batchResults[1].status == AssetReferenceStatus::Ambiguous);
    Require(batchResults[2].status == AssetReferenceStatus::UnsafePath);

    std::filesystem::remove_all(root, cleanup);
    return 0;
}
