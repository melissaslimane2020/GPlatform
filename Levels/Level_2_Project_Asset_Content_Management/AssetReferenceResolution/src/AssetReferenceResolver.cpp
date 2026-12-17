#include "GPlatform/Project/AssetReferenceResolver.hpp"

#include <algorithm>
#include <cctype>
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

        enum class AssetPathState { Safe, Missing, Unsafe, IoError };

        AssetPathState ClassifyAssetPath(const std::filesystem::path& relativePath,
            const std::filesystem::path& projectRoot,
            const std::filesystem::path& assetRoot) noexcept
        {
            try
            {
                if (!IsSafeRelative(relativePath)) return AssetPathState::Unsafe;
                std::error_code error;
                const auto candidate = std::filesystem::canonical(projectRoot / relativePath, error);
                if (error)
                    return error == std::errc::no_such_file_or_directory
                        ? AssetPathState::Missing : AssetPathState::IoError;
                if (!IsWithin(candidate, assetRoot)) return AssetPathState::Unsafe;
                const auto status = std::filesystem::status(candidate, error);
                if (error) return AssetPathState::IoError;
                return std::filesystem::is_regular_file(status)
                    ? AssetPathState::Safe : AssetPathState::Missing;
            }
            catch (...) { return AssetPathState::IoError; }
        }
    }

    std::optional<std::string> NormalizeSha256(std::string_view value) noexcept
    {
        try
        {
            if (value.size() != 64) return std::nullopt;
            std::string normalized;
            normalized.reserve(value.size());
            for (const unsigned char ch : value)
            {
                if (!std::isxdigit(ch)) return std::nullopt;
                normalized.push_back(static_cast<char>(std::tolower(ch)));
            }
            return normalized;
        }
        catch (...) { return std::nullopt; }
    }

    AssetReferenceResolver::AssetReferenceResolver(const AssetRegistry& registry,
        std::filesystem::path projectRoot, std::filesystem::path assetDirectory)
        : m_registry(registry)
    {
        try
        {
            if (!IsSafeRelative(assetDirectory)) return;
            std::error_code error;
            const auto absoluteRoot = std::filesystem::absolute(std::move(projectRoot), error);
            if (error) return;
            m_projectRoot = std::filesystem::canonical(absoluteRoot, error);
            if (error || !std::filesystem::is_directory(m_projectRoot, error) || error) return;

            m_assetRoot = std::filesystem::canonical(m_projectRoot / assetDirectory, error);
            if (error || !std::filesystem::is_directory(m_assetRoot, error) || error) return;
            if (!IsWithin(m_assetRoot, m_projectRoot)) return;
            m_contextValid = true;
        }
        catch (...) { m_contextValid = false; }
    }

    bool AssetReferenceResolver::IsSafeExistingAssetPath(
        const std::filesystem::path& relativePath) const noexcept
    {
        return m_contextValid &&
            ClassifyAssetPath(relativePath, m_projectRoot, m_assetRoot) == AssetPathState::Safe;
    }

    AssetReferenceResolution AssetReferenceResolver::Resolve(
        const AssetReference& reference, const ResolutionPolicy& policy) const noexcept
    {
        try
        {
            const auto snapshot = m_registry.CaptureSnapshot();
            if (!snapshot)
            {
                AssetReferenceResolution failed{};
                failed.status = AssetReferenceStatus::IoError;
                return failed;
            }
            return ResolveAgainstSnapshot(reference, policy, *snapshot);
        }
        catch (...)
        {
            AssetReferenceResolution failed{};
            failed.status = AssetReferenceStatus::IoError;
            return failed;
        }
    }

    AssetReferenceResolution AssetReferenceResolver::ResolveAgainstSnapshot(
        const AssetReference& reference, const ResolutionPolicy& policy,
        const AssetRegistrySnapshot& snapshot) const noexcept
    {
        AssetReferenceResolution result{};
        result.registryGeneration = snapshot.generation;
        try
        {
            if (!m_contextValid)
            {
                result.status = AssetReferenceStatus::InvalidRegistryContext;
                return result;
            }

            std::optional<std::string> digest;
            if (!reference.contentSha256.empty())
            {
                digest = NormalizeSha256(reference.contentSha256);
                if (!digest)
                {
                    result.status = AssetReferenceStatus::HashMalformed;
                    return result;
                }
            }

            if (!reference.lastKnownRelativePath.empty() &&
                !IsSafeRelative(reference.lastKnownRelativePath))
            {
                result.status = AssetReferenceStatus::UnsafePath;
                return result;
            }

            bool guidConflict = false;
            if (!reference.assetGuid.empty())
            {
                if (const auto* byGuid = snapshot.FindById(reference.assetGuid))
                {
                    if (reference.expectedType != AssetType::Unknown &&
                        byGuid->type != reference.expectedType)
                    {
                        if (!policy.allowRecoveryAfterGuidConflict)
                        {
                            result.status = AssetReferenceStatus::TypeMismatch;
                            result.candidateCount = 1;
                            return result;
                        }
                        guidConflict = true;
                    }
                    if (digest && !guidConflict)
                    {
                        const auto indexedDigest = NormalizeSha256(byGuid->metadata.sha256);
                        if (!indexedDigest)
                        {
                            result.status = AssetReferenceStatus::HashUnavailable;
                            result.candidateCount = 1;
                            return result;
                        }
                        if (*indexedDigest != *digest)
                        {
                            if (!policy.allowRecoveryAfterGuidConflict)
                            {
                                result.status = AssetReferenceStatus::ContentMismatch;
                                result.candidateCount = 1;
                                return result;
                            }
                            guidConflict = true;
                        }
                    }

                    if (!guidConflict)
                    {
                    const auto pathState = ClassifyAssetPath(byGuid->relativePath, m_projectRoot, m_assetRoot);
                    if (pathState != AssetPathState::Safe)
                    {
                        result.status = pathState == AssetPathState::Unsafe ? AssetReferenceStatus::UnsafePath :
                            (pathState == AssetPathState::Missing ? AssetReferenceStatus::Missing : AssetReferenceStatus::IoError);
                        return result;
                    }
                    result.status = AssetReferenceStatus::ResolvedByGuid;
                    result.asset = *byGuid;
                    result.candidateCount = 1;
                    return result;
                    }
                }
            }

            // An extant GUID with conflicting evidence is terminal unless a migration
            // caller explicitly enables recovery after identity conflict.
            if (guidConflict && !policy.allowRecoveryAfterGuidConflict)
            {
                result.status = AssetReferenceStatus::ContentMismatch;
                return result;
            }

            if (policy.allowLegacyPath && !reference.lastKnownRelativePath.empty())
            {
                if (const auto* byPath = snapshot.FindByPath(reference.lastKnownRelativePath))
                {
                    if (reference.expectedType != AssetType::Unknown &&
                        byPath->type != reference.expectedType)
                    {
                        result.status = AssetReferenceStatus::TypeMismatch;
                        result.candidateCount = 1;
                        return result;
                    }
                    if (digest)
                    {
                        const auto indexedDigest = NormalizeSha256(byPath->metadata.sha256);
                        if (!indexedDigest)
                        {
                            result.status = AssetReferenceStatus::HashUnavailable;
                            result.candidateCount = 1;
                            return result;
                        }
                        if (*indexedDigest != *digest)
                        {
                            result.status = AssetReferenceStatus::ContentMismatch;
                            result.candidateCount = 1;
                            return result;
                        }
                    }
                    const auto pathState = ClassifyAssetPath(byPath->relativePath, m_projectRoot, m_assetRoot);
                    if (pathState != AssetPathState::Safe)
                    {
                        result.status = pathState == AssetPathState::Unsafe ? AssetReferenceStatus::UnsafePath :
                            (pathState == AssetPathState::Missing ? AssetReferenceStatus::Missing : AssetReferenceStatus::IoError);
                        return result;
                    }
                    result.status = AssetReferenceStatus::ResolvedByPath;
                    result.asset = *byPath;
                    result.candidateCount = 1;
                    return result;
                }
            }

            if (policy.allowContentRecovery && digest)
            {
                bool typeMismatch = false;
                bool unsafeCandidate = false;
                bool ioFailure = false;
                if (const auto* indices = snapshot.FindBySha256(*digest))
                {
                    for (const auto index : *indices)
                    {
                        if (index >= snapshot.assets.size()) continue;
                        const auto& candidate = snapshot.assets[index];
                        if (reference.expectedType != AssetType::Unknown &&
                            candidate.type != reference.expectedType)
                        {
                            typeMismatch = true;
                            continue;
                        }
                        const auto pathState = ClassifyAssetPath(candidate.relativePath, m_projectRoot, m_assetRoot);
                        if (pathState == AssetPathState::Unsafe) { unsafeCandidate = true; continue; }
                        if (pathState == AssetPathState::IoError) { ioFailure = true; continue; }
                        if (pathState != AssetPathState::Safe) continue;
                        ++result.candidateCount;
                        if (result.candidateCount == 1) result.asset = candidate;
                    }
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
                if (typeMismatch)
                {
                    result.status = AssetReferenceStatus::TypeMismatch;
                    return result;
                }
                if (unsafeCandidate)
                {
                    result.status = AssetReferenceStatus::UnsafePath;
                    return result;
                }
                if (ioFailure)
                {
                    result.status = AssetReferenceStatus::IoError;
                    return result;
                }
            }

            result.status = AssetReferenceStatus::Missing;
            return result;
        }
        catch (...)
        {
            result.status = AssetReferenceStatus::IoError;
            result.candidateCount = 0;
            return result;
        }
    }

    bool AssetReferenceResolver::ResolveAndRebind(AssetReference& reference,
        AssetReferenceResolution* resolution, const ResolutionPolicy& policy) const noexcept
    {
        const auto resolved = Resolve(reference, policy);
        if (resolution) *resolution = resolved;
        if (!resolved.IsResolved()) return false;

        AssetReference updated = reference;
        updated.assetGuid = resolved.asset.id;
        updated.lastKnownRelativePath = resolved.asset.relativePath;
        if (!resolved.asset.metadata.sha256.empty())
        {
            const auto digest = NormalizeSha256(resolved.asset.metadata.sha256);
            if (!digest) return false;
            updated.contentSha256 = *digest;
        }
        reference = std::move(updated);
        return true;
    }

    std::vector<AssetReferenceResolution> AssetReferenceResolver::Validate(
        const std::vector<AssetReference>& references, const ResolutionPolicy& policy) const
    {
        std::vector<AssetReferenceResolution> results;
        results.reserve(references.size());
        const auto snapshot = m_registry.CaptureSnapshot();
        if (!snapshot)
        {
            results.resize(references.size());
            for (auto& result : results) result.status = AssetReferenceStatus::IoError;
            return results;
        }
        for (const auto& reference : references)
            results.push_back(ResolveAgainstSnapshot(reference, policy, *snapshot));
        return results;
    }
}
