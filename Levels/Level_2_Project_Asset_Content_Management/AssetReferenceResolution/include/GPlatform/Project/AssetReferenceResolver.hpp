#pragma once

#include "GPlatform/Project/AssetRegistry.hpp"

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Project
{
    enum class AssetReferenceStatus : std::uint8_t
    {
        ResolvedByGuid,
        ResolvedByPath,
        RecoveredByContent,
        Missing,
        Ambiguous,
        TypeMismatch,
        ContentMismatch,
        UnsafePath
    };

    // A durable reference stores identity first and recovery hints second.
    // contentSha256 is optional for legacy references; when present it is
    // mandatory evidence for path/content recovery.
    struct AssetReference
    {
        std::string assetGuid;
        AssetType expectedType = AssetType::Unknown;
        std::filesystem::path lastKnownRelativePath;
        std::string contentSha256;
    };

    struct AssetReferenceResolution
    {
        AssetReferenceStatus status = AssetReferenceStatus::Missing;
        AssetRecord asset;
        std::size_t candidateCount = 0;

        [[nodiscard]] bool IsResolved() const noexcept
        {
            return status == AssetReferenceStatus::ResolvedByGuid ||
                status == AssetReferenceStatus::ResolvedByPath ||
                status == AssetReferenceStatus::RecoveredByContent;
        }
    };

    // Resolves stale references against the project's current registry snapshot.
    // It never guesses between duplicate-content candidates and never accepts
    // absolute/traversal paths or files outside the project asset directory.
    class AssetReferenceResolver final
    {
    public:
        AssetReferenceResolver(const AssetRegistry& registry,
            std::filesystem::path projectRoot,
            std::filesystem::path assetDirectory);

        [[nodiscard]] AssetReferenceResolution Resolve(const AssetReference& reference) const noexcept;

        // Updates the durable GUID/path/hash only after an unambiguous successful
        // resolution. On failure the input reference is left untouched.
        [[nodiscard]] bool ResolveAndRebind(AssetReference& reference,
            AssetReferenceResolution* resolution = nullptr) const noexcept;

        [[nodiscard]] std::vector<AssetReferenceResolution> Validate(
            const std::vector<AssetReference>& references) const;

    private:
        [[nodiscard]] bool IsSafeExistingAssetPath(
            const std::filesystem::path& relativePath) const noexcept;
        [[nodiscard]] bool Matches(const AssetRecord& asset,
            const AssetReference& reference) const noexcept;

        const AssetRegistry& m_registry;
        std::filesystem::path m_projectRoot;
        std::filesystem::path m_assetRoot;
    };
}
