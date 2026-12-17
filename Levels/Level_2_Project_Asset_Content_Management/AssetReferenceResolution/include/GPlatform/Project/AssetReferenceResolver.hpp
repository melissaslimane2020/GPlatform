#pragma once

#include "GPlatform/Project/AssetRegistry.hpp"

#include <cstddef>
#include <cstdint>
#include <atomic>
#include <functional>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GPlatform::Project
{
    // Existing values remain in their original order for source/serialized compatibility.
    enum class AssetReferenceStatus : std::uint8_t
    {
        ResolvedByGuid,
        ResolvedByPath,
        RecoveredByContent,
        Missing,
        Ambiguous,
        TypeMismatch,
        ContentMismatch,
        UnsafePath,
        HashMalformed,
        HashUnavailable,
        InvalidRegistryContext,
        IoError,
        Cancelled,
        NamespaceMismatch
    };

    // A durable reference stores identity first and recovery hints second.
    // SHA-256 is optional for legacy references; when present it is mandatory evidence.
    struct AssetReference
    {
        std::string assetGuid;
        AssetType expectedType = AssetType::Unknown;
        std::filesystem::path lastKnownRelativePath;
        std::string contentSha256;
        // Empty namespace is accepted only for pre-v5 references under the
        // explicit legacy compatibility policy.
        RegistryNamespace registryNamespace;
    };

    // Conservative by default: an existing GUID with conflicting evidence is terminal.
    // Recovery is permitted only after the primary GUID is absent, unless an explicit
    // migration caller opts into recovery after an identity conflict.
    struct ResolutionPolicy
    {
        bool allowLegacyPath = true;
        bool allowContentRecovery = true;
        bool allowRecoveryAfterGuidConflict = false;
        bool allowLegacyNamespace = true;
    };

    // Batch callbacks execute synchronously on the caller thread. The cancellation
    // flag is observed between references; already completed results are retained.
    struct BatchValidationOptions
    {
        const std::atomic_bool* cancellationFlag = nullptr;
        std::function<void(std::size_t completed, std::size_t total)> progress;
    };

    [[nodiscard]] std::optional<std::string> NormalizeSha256(std::string_view value) noexcept;

    // Move-only pinned Windows file handle. Reads are performed from the same
    // validated object that was opened by OpenResolvedAsset(), never by reopening a path.
    class SecureAssetHandle final
    {
    public:
        SecureAssetHandle() noexcept = default;
        ~SecureAssetHandle();
        SecureAssetHandle(const SecureAssetHandle&) = delete;
        SecureAssetHandle& operator=(const SecureAssetHandle&) = delete;
        SecureAssetHandle(SecureAssetHandle&& other) noexcept;
        SecureAssetHandle& operator=(SecureAssetHandle&& other) noexcept;

        [[nodiscard]] bool IsOpen() const noexcept { return m_handle != nullptr; }
        [[nodiscard]] bool ReadAll(std::vector<std::byte>& output,
            std::size_t maximumBytes) const noexcept;

    private:
        explicit SecureAssetHandle(void* handle) noexcept : m_handle(handle) {}
        void* m_handle = nullptr;
        friend class AssetReferenceResolver;
    };

    enum class AssetResolutionPath : std::uint8_t
    {
        None,
        Guid,
        LegacyPath,
        ContentSha256,
        Rejected
    };

    enum class AssetResolutionDiagnosticCode : std::uint16_t
    {
        ResolvedByGuid,
        ResolvedByLegacyPath,
        RecoveredByContent,
        ReferenceMissing,
        MultipleContentCandidates,
        ExpectedTypeMismatch,
        ContentIdentityMismatch,
        UnsafeReferencePath,
        InvalidContentHash,
        RegistryContentHashUnavailable,
        InvalidRegistryContext,
        RegistryIoFailure,
        OperationCancelled,
        ProjectNamespaceMismatch
    };

    enum class AssetResolutionDiagnosticSeverity : std::uint8_t
    {
        Info,
        Warning,
        Error
    };

    struct AssetResolutionDiagnostic
    {
        AssetResolutionDiagnosticCode code = AssetResolutionDiagnosticCode::ReferenceMissing;
        AssetResolutionDiagnosticSeverity severity = AssetResolutionDiagnosticSeverity::Error;
        std::string message;
        std::string recoveryAction;
    };

    // Captures the exact snapshot and evidence considered by one resolution decision.
    // Digests are normalized lowercase SHA-256 strings when available.
    struct AssetResolutionProvenance
    {
        AssetResolutionPath path = AssetResolutionPath::None;
        std::vector<AssetResolutionPath> attemptedPaths;
        std::uint64_t registryGeneration = 0;
        RegistryNamespace registryNamespace;
        std::string requestedGuid;
        std::string requestedRelativePath;
        std::string requestedSha256;
        std::string matchedGuid;
        std::string matchedRelativePath;
        std::string matchedSha256;
        std::size_t candidateCount = 0;
    };

    struct AssetReferenceResolution
    {
        AssetReferenceStatus status = AssetReferenceStatus::Missing;
        AssetRecord asset;
        std::size_t candidateCount = 0;
        std::uint64_t registryGeneration = 0;
        RegistryNamespace registryNamespace;
        AssetResolutionProvenance provenance;
        std::vector<AssetResolutionDiagnostic> diagnostics;

        [[nodiscard]] bool IsResolved() const noexcept
        {
            return status == AssetReferenceStatus::ResolvedByGuid ||
                status == AssetReferenceStatus::ResolvedByPath ||
                status == AssetReferenceStatus::RecoveredByContent;
        }
    };

    enum class RebindPlanStatus : std::uint8_t
    {
        Empty,
        Ready,
        NoChanges,
        UnresolvedReferences,
        InvalidSnapshot,
        StaleRegistry,
        StaleReferences,
        Applied,
        Undone
    };

    struct RebindPlanEntry
    {
        std::size_t referenceIndex = 0;
        AssetReference before;
        AssetReference after;
        AssetReferenceResolution resolution;
    };

    // A reviewable, single-snapshot transaction over a caller-owned reference array.
    // The complete source array is retained to prevent applying over unrelated edits.
    struct RebindPlan
    {
        RebindPlanStatus status = RebindPlanStatus::Empty;
        const AssetRegistry* registryIdentity = nullptr;
        std::uint64_t registryGeneration = 0;
        RegistryNamespace registryNamespace;
        std::vector<AssetReference> sourceReferences;
        std::vector<AssetReference> appliedReferences;
        std::vector<AssetReferenceResolution> preview;
        std::vector<RebindPlanEntry> entries;
        bool allowPartial = false;
        bool applied = false;
    };

    // Resolves references against a stable Registry snapshot. Resolve() alone is a
    // path-bearing preflight; consumers that read bytes must call OpenResolvedAsset()
    // and retain its pinned handle rather than reopening AssetRecord::relativePath.
    class AssetReferenceResolver final
    {
    public:
        AssetReferenceResolver(const AssetRegistry& registry,
            std::filesystem::path projectRoot,
            std::filesystem::path assetDirectory);

        [[nodiscard]] bool IsContextValid() const noexcept { return m_contextValid; }

        [[nodiscard]] bool OpenResolvedAsset(const AssetReference& reference,
            SecureAssetHandle& output, AssetReferenceResolution* resolution = nullptr,
            const ResolutionPolicy& policy = {}) const noexcept;

        [[nodiscard]] AssetReferenceResolution Resolve(const AssetReference& reference,
            const ResolutionPolicy& policy = {}) const noexcept;

        [[nodiscard]] bool ResolveAndRebind(AssetReference& reference,
            AssetReferenceResolution* resolution = nullptr,
            const ResolutionPolicy& policy = {}) const noexcept;

        // Build is read-only. By default, one unresolved item blocks the whole plan;
        // partial application must be explicitly requested by the caller.
        [[nodiscard]] bool BuildRebindPlan(const std::vector<AssetReference>& references,
            RebindPlan& plan, const ResolutionPolicy& policy = {},
            bool allowPartial = false) const noexcept;

        // Apply is atomic with respect to the caller-owned vector (staged copy + swap).
        // It rejects stale Registry snapshots and any edits since plan creation.
        [[nodiscard]] bool ApplyRebindPlan(std::vector<AssetReference>& references,
            RebindPlan& plan) const noexcept;

        // Undo restores the exact source vector only if the applied vector is unchanged.
        [[nodiscard]] bool UndoRebindPlan(std::vector<AssetReference>& references,
            RebindPlan& plan) const noexcept;

        [[nodiscard]] std::vector<AssetReferenceResolution> Validate(
            const std::vector<AssetReference>& references,
            const ResolutionPolicy& policy = {}) const;

        [[nodiscard]] std::vector<AssetReferenceResolution> Validate(
            const std::vector<AssetReference>& references,
            const ResolutionPolicy& policy,
            const BatchValidationOptions& options) const;

    private:
        [[nodiscard]] AssetReferenceResolution ResolveAgainstSnapshot(
            const AssetReference& reference, const ResolutionPolicy& policy,
            const AssetRegistrySnapshot& snapshot) const noexcept;


        const AssetRegistry& m_registry;
        std::filesystem::path m_projectRoot;
        std::filesystem::path m_assetRoot;
        bool m_contextValid = false;
    };
}
