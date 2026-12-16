#include "GPlatform/Project/AssetReferenceResolver.hpp"

#include <algorithm>
#include <system_error>

namespace GPlatform::Project
{
    namespace
    {
        bool IsWithin(const std::filesystem::path& candidate,
            const std::filesystem::path& parent) noexcept
        {
            auto child = candidate.begin();
            auto base = parent.begin();
            for (; base != parent.end(); ++base, ++child)
            {
                if (child == candidate.end() || *child != *base) return false;
            }
            return true;
        }

        bool IsSafeRelative(const std::filesystem::path& path) noexcept
        {
            if (path.empty() || path.is_absolute() || path.has_root_name() || path.has_root_directory())
                return false;
            for (const auto& part : path)
                if (part == "..") return false;
            return true;
        }
    }

    AssetReferenceResolver::AssetReferenceResolver(const AssetRegistry& registry,
        std::filesystem::path projectRoot, std::filesystem::path assetDirectory)
        : m_registry(registry),
          m_projectRoot(std::filesystem::absolute(std::move(projectRoot)).lexically_normal()),
          m_assetRoot((m_projectRoot / std::move(assetDirectory)).lexically_normal())
    {
    }

    bool AssetReferenceResolver::IsSafeExistingAssetPath(
        const std::filesystem::path& relativePath) const noexcept
    {
        try
        {
            if (!IsSafeRelative(relativePath)) return false;
            std::error_code error;
            const auto root = std::filesystem::weakly_canonical(m_assetRoot, error);
            if (error) return false;
            const auto candidate = std::filesystem::weakly_canonical(
                m_projectRoot / relativePath, error);
            if (error || !IsWithin(candidate, root)) return false;
            return std::filesystem::is_regular_file(candidate, error) && !error;
        }
        catch (...) { return false; }
    }

    bool AssetReferenceResolver::Matches(const AssetRecord& asset,
        const AssetReference& reference) const noexcept
    {
        if (reference.expectedType != AssetType::Unknown &&
            asset.type != reference.expectedType) return false;
        if (!reference.contentSha256.empty() &&
            (asset.metadata.sha256.empty() ||
             asset.metadata.sha256 != reference.contentSha256)) return false;
        return IsSafeExistingAssetPath(asset.relativePath);
    }

    AssetReferenceResolution AssetReferenceResolver::Resolve(
        const AssetReference& reference) const noexcept
    {
        AssetReferenceResolution result{};
        try
        {
            if (!reference.lastKnownRelativePath.empty() &&
                !IsSafeRelative(reference.lastKnownRelativePath))
            {
                result.status = AssetReferenceStatus::UnsafePath;
                return result;
            }

            bool identityMismatch = false;
            if (!reference.assetGuid.empty())
            {
                if (const auto* byGuid = m_registry.FindById(reference.assetGuid))
                {
                    if (Matches(*byGuid, reference))
                    {
                        result.status = AssetReferenceStatus::ResolvedByGuid;
                        result.asset = *byGuid;
                        result.candidateCount = 1;
                        return result;
                    }
                    identityMismatch = true;
                }
            }

            if (!reference.lastKnownRelativePath.empty())
            {
                if (const auto* byPath = m_registry.FindByPath(reference.lastKnownRelativePath))
                {
                    if (Matches(*byPath, reference))
                    {
                        result.status = AssetReferenceStatus::ResolvedByPath;
                        result.asset = *byPath;
                        result.candidateCount = 1;
                        return result;
                    }
                    identityMismatch = true;
                }
            }

            if (!reference.contentSha256.empty())
            {
                for (const auto& candidate : m_registry.GetAssets())
                {
                    if (candidate.metadata.sha256 != reference.contentSha256) continue;
                    if (reference.expectedType != AssetType::Unknown &&
                        candidate.type != reference.expectedType) continue;
                    if (!IsSafeExistingAssetPath(candidate.relativePath)) continue;
                    ++result.candidateCount;
                    if (result.candidateCount == 1) result.asset = candidate;
                }
                if (result.candidateCount == 1)
                {
                    result.status = AssetReferenceStatus::RecoveredByContent;
                    return result;
                }
                if (result.candidateCount > 1)
                {
                    result.status = AssetReferenceStatus::Ambiguous;
                    return result;
                }
            }

            result.status = identityMismatch
                ? AssetReferenceStatus::ContentMismatch
                : AssetReferenceStatus::Missing;
            return result;
        }
        catch (...)
        {
            result.status = AssetReferenceStatus::Missing;
            result.candidateCount = 0;
            return result;
        }
    }

    bool AssetReferenceResolver::ResolveAndRebind(AssetReference& reference,
        AssetReferenceResolution* resolution) const noexcept
    {
        const auto resolved = Resolve(reference);
        if (resolution) *resolution = resolved;
        if (!resolved.IsResolved()) return false;

        AssetReference updated = reference;
        updated.assetGuid = resolved.asset.id;
        updated.lastKnownRelativePath = resolved.asset.relativePath;
        if (!resolved.asset.metadata.sha256.empty())
            updated.contentSha256 = resolved.asset.metadata.sha256;
        reference = std::move(updated);
        return true;
    }

    std::vector<AssetReferenceResolution> AssetReferenceResolver::Validate(
        const std::vector<AssetReference>& references) const
    {
        std::vector<AssetReferenceResolution> results;
        results.reserve(references.size());
        for (const auto& reference : references)
            results.push_back(Resolve(reference));
        return results;
    }
}
