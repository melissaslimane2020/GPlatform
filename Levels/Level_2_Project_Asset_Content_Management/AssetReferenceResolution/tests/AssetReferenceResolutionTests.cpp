#include "GPlatform/Project/AssetReferenceResolver.hpp"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <utility>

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
    Require(resolver.IsContextValid());
    AssetReferenceResolver invalidResolver(registry, root / "missing-project", "Assets");
    Require(!invalidResolver.IsContextValid());
    const auto invalidContextResult = invalidResolver.Resolve({});
    Require(invalidContextResult.status == AssetReferenceStatus::InvalidRegistryContext);
    Require(invalidContextResult.diagnostics.front().code == AssetResolutionDiagnosticCode::InvalidRegistryContext);

    const auto initialSnapshot = registry.CaptureSnapshot();
    Require(initialSnapshot && initialSnapshot->generation > 0);
    Require(initialSnapshot->FindById(original.id) != nullptr);
    const auto initialGeneration = initialSnapshot->generation;
    Require(initialSnapshot->registryNamespace.IsValid());

    AssetRegistry reopenedRegistry;
    Require(reopenedRegistry.Scan(root, "Assets"));
    const auto reopenedSnapshot = reopenedRegistry.CaptureSnapshot();
    Require(reopenedSnapshot->registryNamespace == initialSnapshot->registryNamespace);

    AssetReference direct{original.id, original.type, original.relativePath, original.metadata.sha256};
    direct.registryNamespace = initialSnapshot->registryNamespace;
    auto resolved = resolver.Resolve(direct);
    Require(resolved.registryGeneration == initialGeneration);
    Require(resolved.status == AssetReferenceStatus::ResolvedByGuid);
    Require(resolved.IsResolved() && resolved.asset.id == original.id);
    Require(resolved.provenance.path == AssetResolutionPath::Guid);
    Require(resolved.provenance.registryGeneration == initialGeneration);
    Require(resolved.provenance.registryNamespace == initialSnapshot->registryNamespace);
    Require(resolved.provenance.requestedGuid == direct.assetGuid);
    Require(resolved.provenance.matchedGuid == original.id);
    Require(resolved.provenance.matchedRelativePath == original.relativePath.generic_string());
    Require(resolved.provenance.requestedSha256 == original.metadata.sha256);
    Require(resolved.diagnostics.size() == 1);
    Require(resolved.diagnostics.front().code == AssetResolutionDiagnosticCode::ResolvedByGuid);
    Require(resolved.diagnostics.front().severity == AssetResolutionDiagnosticSeverity::Info);
    Require(!resolved.diagnostics.front().recoveryAction.empty());

    AssetReference legacyPathOnly{"deleted-guid-for-path-test", original.type,
        original.relativePath, original.metadata.sha256};
    const auto pathOnlyResult = resolver.Resolve(legacyPathOnly);
    Require(pathOnlyResult.status == AssetReferenceStatus::ResolvedByPath);
    Require(pathOnlyResult.provenance.path == AssetResolutionPath::LegacyPath);
    Require(pathOnlyResult.provenance.attemptedPaths.size() == 2);
    Require(pathOnlyResult.provenance.attemptedPaths[0] == AssetResolutionPath::Guid);
    Require(pathOnlyResult.provenance.attemptedPaths[1] == AssetResolutionPath::LegacyPath);
    Require(pathOnlyResult.diagnostics.front().code == AssetResolutionDiagnosticCode::ResolvedByLegacyPath);

    // Legacy path-only references can be upgraded, but only after live content
    // verification; the rebind writes the current project namespace and digest.
    AssetReference legacyPathRebind = legacyPathOnly;
    AssetReferenceResolution legacyPathRebindResult;
    Require(resolver.ResolveAndRebind(legacyPathRebind, &legacyPathRebindResult));
    Require(legacyPathRebindResult.status == AssetReferenceStatus::ResolvedByPath);
    Require(legacyPathRebind.assetGuid == original.id);
    Require(legacyPathRebind.lastKnownRelativePath == original.relativePath);
    Require(legacyPathRebind.contentSha256 == original.metadata.sha256);
    Require(legacyPathRebind.registryNamespace == initialSnapshot->registryNamespace);

    AssetReference foreignProject = direct;
    foreignProject.registryNamespace.projectId.value = "00000000-0000-4000-8000-000000000001";
    const auto foreignResult = resolver.Resolve(foreignProject);
    Require(foreignResult.status == AssetReferenceStatus::NamespaceMismatch);
    Require(foreignResult.diagnostics.size() == 1);
    Require(foreignResult.diagnostics.front().code == AssetResolutionDiagnosticCode::ProjectNamespaceMismatch);
    Require(foreignResult.provenance.registryNamespace == initialSnapshot->registryNamespace);

    AssetReference legacyReference = direct;
    legacyReference.registryNamespace = {};
    const auto legacyPathResult = resolver.Resolve(legacyReference);
    Require(legacyPathResult.IsResolved());
    Require(legacyPathResult.provenance.path == AssetResolutionPath::Guid);
    ResolutionPolicy rejectLegacyNamespace{};
    rejectLegacyNamespace.allowLegacyNamespace = false;
    Require(resolver.Resolve(legacyReference, rejectLegacyNamespace).status ==
        AssetReferenceStatus::NamespaceMismatch);

    SecureAssetHandle pinnedAsset;
    AssetReferenceResolution openResolution;
    Require(resolver.OpenResolvedAsset(direct, pinnedAsset, &openResolution));
    Require(pinnedAsset.IsOpen());
    Require(openResolution.status == AssetReferenceStatus::ResolvedByGuid);
    std::vector<std::byte> openedBytes;
    Require(!pinnedAsset.ReadAll(openedBytes, 4));
    Require(openedBytes.empty());
    Require(pinnedAsset.ReadAll(openedBytes, 1024));
    Require(std::string(reinterpret_cast<const char*>(openedBytes.data()), openedBytes.size()) ==
        "stable-asset-payload");
    std::error_code pinnedRenameError;
    std::filesystem::rename(root / "Assets" / "soldier.bin",
        root / "Assets" / "pinned-rename-attempt.bin", pinnedRenameError);
    Require(static_cast<bool>(pinnedRenameError));
    pinnedAsset = SecureAssetHandle{};

    // A file modified after Registry scan cannot pass secure-open verification,
    // even when the stale registry metadata and reference still agree with each other.
    Write(root / "Assets" / "soldier.bin", "tampered-after-registry-scan");
    SecureAssetHandle rejectedTamperedAsset;
    Require(!resolver.OpenResolvedAsset(direct, rejectedTamperedAsset, &openResolution));
    Require(openResolution.status == AssetReferenceStatus::ContentMismatch);
    Require(openResolution.diagnostics.size() == 1);
    Require(openResolution.diagnostics.front().code == AssetResolutionDiagnosticCode::ContentIdentityMismatch);
    Require(openResolution.provenance.path == AssetResolutionPath::Guid);
    Require(!rejectedTamperedAsset.IsOpen());

    // Direct rebinding must enforce the same live-byte verification as secure open.
    AssetReference tamperedReference = direct;
    const auto tamperedReferenceBefore = tamperedReference;
    Require(!resolver.ResolveAndRebind(tamperedReference, &openResolution));
    Require(openResolution.status == AssetReferenceStatus::ContentMismatch);
    Require(tamperedReference.assetGuid == tamperedReferenceBefore.assetGuid);
    Require(tamperedReference.lastKnownRelativePath == tamperedReferenceBefore.lastKnownRelativePath);
    Require(tamperedReference.contentSha256 == tamperedReferenceBefore.contentSha256);
    Require(tamperedReference.registryNamespace == tamperedReferenceBefore.registryNamespace);
    Write(root / "Assets" / "soldier.bin", "stable-asset-payload");

    // If the platform grants symlink creation, an indexed link to outside the asset
    // root must still fail resolution after canonical target validation.
    Write(root / "outside.bin", "outside-payload");
    std::error_code symlinkError;
    std::filesystem::create_symlink(root / "outside.bin",
        root / "Assets" / "outside-link.bin", symlinkError);
    if (!symlinkError)
    {
        Require(registry.Scan(root, "Assets"));
        const auto linkRecord = std::find_if(registry.GetAssets().begin(), registry.GetAssets().end(),
            [](const AssetRecord& asset) {
                return asset.relativePath.filename() == "outside-link.bin" ||
                    asset.relativePath.filename() == "outside.bin";
            });
        Require(linkRecord != registry.GetAssets().end());
        AssetReference outsideLink{linkRecord->id, linkRecord->type,
            linkRecord->relativePath, linkRecord->metadata.sha256};
        Require(resolver.Resolve(outsideLink).status == AssetReferenceStatus::UnsafePath);
        const auto outsideLinkBefore = outsideLink;
        Require(!resolver.ResolveAndRebind(outsideLink));
        Require(outsideLink.assetGuid == outsideLinkBefore.assetGuid);
        Require(outsideLink.lastKnownRelativePath == outsideLinkBefore.lastKnownRelativePath);
        Require(outsideLink.contentSha256 == outsideLinkBefore.contentSha256);
    }

    auto uppercaseDigest = direct;
    for (auto& ch : uppercaseDigest.contentSha256)
        if (ch >= 'a' && ch <= 'f') ch = static_cast<char>(ch - 'a' + 'A');
    Require(resolver.Resolve(uppercaseDigest).status == AssetReferenceStatus::ResolvedByGuid);
    AssetReference malformedDigest = direct;
    malformedDigest.contentSha256 = "not-a-sha256";
    const auto malformedResult = resolver.Resolve(malformedDigest);
    Require(malformedResult.status == AssetReferenceStatus::HashMalformed);
    Require(malformedResult.diagnostics.front().code == AssetResolutionDiagnosticCode::InvalidContentHash);

    AssetReference guidTypeConflict = direct;
    guidTypeConflict.expectedType = AssetType::Texture;
    const auto typeMismatchResult = resolver.Resolve(guidTypeConflict);
    Require(typeMismatchResult.status == AssetReferenceStatus::TypeMismatch);
    Require(typeMismatchResult.diagnostics.front().code == AssetResolutionDiagnosticCode::ExpectedTypeMismatch);
    guidTypeConflict.contentSha256.clear();
    ResolutionPolicy noDigestMigration{};
    noDigestMigration.allowRecoveryAfterGuidConflict = true;
    Require(resolver.Resolve(guidTypeConflict, noDigestMigration).status ==
        AssetReferenceStatus::TypeMismatch);
    AssetReference guidContentConflict = direct;
    guidContentConflict.contentSha256 = std::string(64, '0');
    const auto contentMismatchResult = resolver.Resolve(guidContentConflict);
    Require(contentMismatchResult.status == AssetReferenceStatus::ContentMismatch);
    Require(contentMismatchResult.diagnostics.front().code == AssetResolutionDiagnosticCode::ContentIdentityMismatch);
    AssetReference pathWrongType{"deleted-guid", AssetType::Texture, original.relativePath, {}};
    Require(resolver.Resolve(pathWrongType).status == AssetReferenceStatus::TypeMismatch);

    // Explicit migration policy is the only way to recover past an extant GUID conflict.
    Write(root / "Assets" / "alternate.bin", "alternate-payload");
    Require(registry.Scan(root, "Assets"));
    const auto rescannedSnapshot = registry.CaptureSnapshot();
    Require(rescannedSnapshot->generation > initialGeneration);
    Require(rescannedSnapshot->FindById(original.id) != nullptr);
    Require(initialSnapshot->generation == initialGeneration);
    Require(initialSnapshot->assets.size() == 1);
    Require(rescannedSnapshot->FindBySha256(original.metadata.sha256) != nullptr);
    AssetReference conflictingIdentity{original.id, AssetType::Unknown,
        original.relativePath, {}};
    const auto alternate = std::find_if(registry.GetAssets().begin(), registry.GetAssets().end(),
        [](const AssetRecord& asset) { return asset.relativePath.filename() == "alternate.bin"; });
    Require(alternate != registry.GetAssets().end());
    conflictingIdentity.contentSha256 = alternate->metadata.sha256;
    Require(resolver.Resolve(conflictingIdentity).status == AssetReferenceStatus::ContentMismatch);
    ResolutionPolicy migrationPolicy{};
    migrationPolicy.allowRecoveryAfterGuidConflict = true;
    resolved = resolver.Resolve(conflictingIdentity, migrationPolicy);
    Require(resolved.status == AssetReferenceStatus::RecoveredByContent);
    Require(resolved.asset.relativePath.filename() == "alternate.bin");

    // A conflicting GUID cannot be rebound through its old path by default.
    AssetReference rejectedConflictRebind = conflictingIdentity;
    const auto rejectedConflictBefore = rejectedConflictRebind;
    Require(!resolver.ResolveAndRebind(rejectedConflictRebind));
    Require(rejectedConflictRebind.assetGuid == rejectedConflictBefore.assetGuid);
    Require(rejectedConflictRebind.lastKnownRelativePath == rejectedConflictBefore.lastKnownRelativePath);
    Require(rejectedConflictRebind.contentSha256 == rejectedConflictBefore.contentSha256);

    // Explicit migration may rebind only after the selected replacement is securely
    // opened and its live bytes match the Registry's captured SHA-256.
    AssetReference migratedConflict = conflictingIdentity;
    AssetReferenceResolution migratedConflictResolution;
    Require(resolver.ResolveAndRebind(migratedConflict, &migratedConflictResolution, migrationPolicy));
    Require(migratedConflictResolution.status == AssetReferenceStatus::RecoveredByContent);
    Require(migratedConflict.assetGuid == alternate->id);
    Require(migratedConflict.lastKnownRelativePath == alternate->relativePath);
    Require(migratedConflict.contentSha256 == alternate->metadata.sha256);
    Require(migratedConflict.registryNamespace == rescannedSnapshot->registryNamespace);

    // A moved/renamed asset receives a new path identity on scan. Its verified
    // digest safely recovers the stale reference without relying on its filename.
    std::filesystem::rename(root / "Assets" / "soldier.bin", root / "Assets" / "infantry.bin");
    Require(registry.Scan(root, "Assets"));
    AssetReference stale{original.id, original.type, original.relativePath, original.metadata.sha256};
    resolved = resolver.Resolve(stale);
    Require(resolved.status == AssetReferenceStatus::RecoveredByContent);
    Require(resolved.provenance.path == AssetResolutionPath::ContentSha256);
    Require(resolved.provenance.attemptedPaths.size() == 3);
    Require(resolved.provenance.attemptedPaths[0] == AssetResolutionPath::Guid);
    Require(resolved.provenance.attemptedPaths[1] == AssetResolutionPath::LegacyPath);
    Require(resolved.provenance.attemptedPaths[2] == AssetResolutionPath::ContentSha256);
    Require(resolved.provenance.requestedGuid == stale.assetGuid);
    Require(resolved.provenance.matchedGuid == resolved.asset.id);
    Require(resolved.diagnostics.front().code == AssetResolutionDiagnosticCode::RecoveredByContent);
    Require(resolved.asset.relativePath == std::filesystem::path("Assets/infantry.bin"));
    Require(resolver.ResolveAndRebind(stale));
    Require(stale.assetGuid == resolved.asset.id);
    Require(stale.lastKnownRelativePath == resolved.asset.relativePath);
    Require(stale.contentSha256 == original.metadata.sha256);
    Require(stale.registryNamespace == initialSnapshot->registryNamespace);

    // Content identity alone is not enough to choose between duplicate files.
    Write(root / "Assets" / "infantry-copy.bin", "stable-asset-payload");
    Require(registry.Scan(root, "Assets"));
    AssetReference ambiguous{ "deleted-guid", AssetType::Unknown, "Assets/missing.bin", original.metadata.sha256 };
    resolved = resolver.Resolve(ambiguous);
    Require(resolved.status == AssetReferenceStatus::Ambiguous);
    Require(resolved.candidateCount == 2);
    Require(resolved.provenance.candidateCount == 2);
    Require(resolved.provenance.path == AssetResolutionPath::None);
    Require(resolved.diagnostics.front().code == AssetResolutionDiagnosticCode::MultipleContentCandidates);
    Require(resolved.diagnostics.front().recoveryAction.find("do not automatically rebind") != std::string::npos);
    const auto unchangedAmbiguousReference = ambiguous;
    Require(!resolver.ResolveAndRebind(ambiguous));
    Require(ambiguous.assetGuid == unchangedAmbiguousReference.assetGuid);
    Require(ambiguous.lastKnownRelativePath == unchangedAmbiguousReference.lastKnownRelativePath);
    Require(ambiguous.contentSha256 == unchangedAmbiguousReference.contentSha256);
    Require(ambiguous.registryNamespace == unchangedAmbiguousReference.registryNamespace);

    // A known digest cannot be rebound to an asset of the wrong declared type.
    AssetReference wrongType{"missing", AssetType::Texture, {}, original.metadata.sha256};
    resolved = resolver.Resolve(wrongType);
    Require(resolved.status == AssetReferenceStatus::TypeMismatch);


    // A caller can disable both recovery channels for strict identity-only checks.
    ResolutionPolicy strictPolicy{};
    strictPolicy.allowLegacyPath = false;
    strictPolicy.allowContentRecovery = false;
    const auto strictMissingResult = resolver.Resolve(ambiguous, strictPolicy);
    Require(strictMissingResult.status == AssetReferenceStatus::Missing);
    Require(strictMissingResult.diagnostics.front().code == AssetResolutionDiagnosticCode::ReferenceMissing);

    // Traversal and absolute paths are rejected before registry lookup.
    AssetReference unsafe{"", AssetType::Unknown, "../outside.bin", {}};
    const auto unsafeResult = resolver.Resolve(unsafe);
    Require(unsafeResult.status == AssetReferenceStatus::UnsafePath);
    Require(unsafeResult.diagnostics.front().code == AssetResolutionDiagnosticCode::UnsafeReferencePath);
    unsafe.lastKnownRelativePath = root / "outside.bin";
    Require(resolver.Resolve(unsafe).status == AssetReferenceStatus::UnsafePath);
    const auto unsafeBeforeRebind = unsafe;
    Require(!resolver.ResolveAndRebind(unsafe));
    Require(unsafe.assetGuid == unsafeBeforeRebind.assetGuid);
    Require(unsafe.lastKnownRelativePath == unsafeBeforeRebind.lastKnownRelativePath);
    Require(unsafe.contentSha256 == unsafeBeforeRebind.contentSha256);
    Require(unsafe.registryNamespace == unsafeBeforeRebind.registryNamespace);

    // Batch validation reports one result per input without mutating references.
    const std::vector<AssetReference> batch{stale, ambiguous, unsafe};
    const auto batchResults = resolver.Validate(batch);
    Require(batchResults.size() == batch.size());
    Require(batchResults[0].registryGeneration == batchResults[1].registryGeneration);
    Require(batchResults[1].registryGeneration == batchResults[2].registryGeneration);
    Require(batchResults[0].IsResolved());
    Require(batchResults[1].status == AssetReferenceStatus::Ambiguous);
    Require(batchResults[2].status == AssetReferenceStatus::UnsafePath);
    Require(batchResults[0].diagnostics.size() == 1);
    Require(batchResults[1].diagnostics.front().code == AssetResolutionDiagnosticCode::MultipleContentCandidates);
    Require(batchResults[2].diagnostics.front().code == AssetResolutionDiagnosticCode::UnsafeReferencePath);

    // Batch progress is reported after each completed reference, and cancellation
    // preserves completed results while explicitly marking the unprocessed tail.
    std::atomic_bool cancelBatch{false};
    std::vector<std::pair<std::size_t, std::size_t>> progressUpdates;
    BatchValidationOptions batchOptions{};
    batchOptions.cancellationFlag = &cancelBatch;
    batchOptions.progress = [&](std::size_t completed, std::size_t total)
    {
        progressUpdates.emplace_back(completed, total);
        if (completed == 1) cancelBatch.store(true, std::memory_order_release);
    };
    const auto cancelledResults = resolver.Validate(batch, ResolutionPolicy{}, batchOptions);
    Require(cancelledResults.size() == batch.size());
    Require(progressUpdates.size() == 1);
    Require(progressUpdates.front().first == 1 && progressUpdates.front().second == batch.size());
    Require(cancelledResults[0].IsResolved());
    Require(cancelledResults[1].status == AssetReferenceStatus::Cancelled);
    Require(cancelledResults[2].status == AssetReferenceStatus::Cancelled);
    Require(cancelledResults[1].registryGeneration == batchResults[1].registryGeneration);
    Require(cancelledResults[1].provenance.registryGeneration == batchResults[1].registryGeneration);
    Require(cancelledResults[1].diagnostics.front().code == AssetResolutionDiagnosticCode::OperationCancelled);

    // Rebind plans are reviewable and read-only until explicitly applied.
    const auto currentAlternate = std::find_if(registry.GetAssets().begin(), registry.GetAssets().end(),
        [](const AssetRecord& asset) { return asset.relativePath.filename() == "alternate.bin"; });
    Require(currentAlternate != registry.GetAssets().end());
    const auto planCandidateGuid = currentAlternate->id;
    AssetReference planCandidate{"retired-plan-guid", AssetType::Unknown,
        "Assets/old-alternate.bin", currentAlternate->metadata.sha256};
    std::vector<AssetReference> transactionReferences{planCandidate, ambiguous};
    const auto transactionOriginal = transactionReferences;
    RebindPlan blockedPlan;
    Require(resolver.BuildRebindPlan(transactionReferences, blockedPlan));
    Require(blockedPlan.status == RebindPlanStatus::UnresolvedReferences);
    Require(blockedPlan.registryGeneration == registry.CaptureSnapshot()->generation);
    Require(blockedPlan.registryNamespace == initialSnapshot->registryNamespace);
    Require(blockedPlan.preview.size() == transactionReferences.size());
    Require(blockedPlan.entries.size() == 1);
    Require(transactionReferences[0].assetGuid == transactionOriginal[0].assetGuid);
    Require(!resolver.ApplyRebindPlan(transactionReferences, blockedPlan));
    Require(transactionReferences[0].assetGuid == transactionOriginal[0].assetGuid);

    // Partial application is opt-in, atomic, and exactly reversible.
    RebindPlan partialPlan;
    Require(resolver.BuildRebindPlan(transactionReferences, partialPlan,
        ResolutionPolicy{}, true));
    Require(partialPlan.status == RebindPlanStatus::Ready);
    Require(partialPlan.entries.size() == 1);
    Require(resolver.ApplyRebindPlan(transactionReferences, partialPlan));
    Require(partialPlan.status == RebindPlanStatus::Applied);
    Require(transactionReferences[0].assetGuid == planCandidateGuid);
    Require(transactionReferences[0].registryNamespace == initialSnapshot->registryNamespace);
    Require(transactionReferences[1].assetGuid == transactionOriginal[1].assetGuid);
    Require(!resolver.ApplyRebindPlan(transactionReferences, partialPlan));
    Require(partialPlan.status == RebindPlanStatus::Applied);
    Require(resolver.UndoRebindPlan(transactionReferences, partialPlan));
    Require(partialPlan.status == RebindPlanStatus::Undone);
    Require(transactionReferences.size() == transactionOriginal.size());
    Require(transactionReferences[0].assetGuid == transactionOriginal[0].assetGuid);
    Require(transactionReferences[0].registryNamespace == transactionOriginal[0].registryNamespace);
    Require(transactionReferences[1].assetGuid == transactionOriginal[1].assetGuid);

    // A changed Registry generation invalidates a prepared plan before any write.
    std::vector<AssetReference> stalePlanReferences{planCandidate};
    const auto stalePlanOriginal = stalePlanReferences;
    RebindPlan stalePlan;
    Require(resolver.BuildRebindPlan(stalePlanReferences, stalePlan));
    Require(stalePlan.status == RebindPlanStatus::Ready);
    Require(registry.Scan(root, "Assets"));
    Require(!resolver.ApplyRebindPlan(stalePlanReferences, stalePlan));
    Require(stalePlan.status == RebindPlanStatus::StaleRegistry);
    Require(stalePlanReferences[0].assetGuid == stalePlanOriginal[0].assetGuid);
    Require(stalePlanReferences[0].registryNamespace == stalePlanOriginal[0].registryNamespace);

    // A plan is bound to its originating Registry object, not merely a matching
    // generation number and project namespace from another registry instance.
    const auto activeGeneration = registry.CaptureSnapshot()->generation;
    AssetRegistry otherRegistry;
    for (std::uint64_t i = 0; i < activeGeneration; ++i)
        Require(otherRegistry.Scan(root, "Assets"));
    Require(otherRegistry.CaptureSnapshot()->generation == activeGeneration);
    Require(otherRegistry.CaptureSnapshot()->registryNamespace == registry.CaptureSnapshot()->registryNamespace);
    AssetReferenceResolver otherResolver(otherRegistry, root, "Assets");
    std::vector<AssetReference> foreignRegistryReferences{planCandidate};
    RebindPlan foreignRegistryPlan;
    Require(resolver.BuildRebindPlan(foreignRegistryReferences, foreignRegistryPlan));
    Require(!otherResolver.ApplyRebindPlan(foreignRegistryReferences, foreignRegistryPlan));
    Require(foreignRegistryPlan.status == RebindPlanStatus::StaleRegistry);
    Require(foreignRegistryReferences[0].assetGuid == planCandidate.assetGuid);

    // Any caller-side edit after preview invalidates the complete transaction.
    std::vector<AssetReference> editedBeforeApply{planCandidate};
    RebindPlan staleReferencesPlan;
    Require(resolver.BuildRebindPlan(editedBeforeApply, staleReferencesPlan));
    editedBeforeApply[0].lastKnownRelativePath = "Assets/caller-edited.bin";
    Require(!resolver.ApplyRebindPlan(editedBeforeApply, staleReferencesPlan));
    Require(staleReferencesPlan.status == RebindPlanStatus::StaleReferences);
    Require(editedBeforeApply[0].lastKnownRelativePath == std::filesystem::path("Assets/caller-edited.bin"));

    // Undo refuses to overwrite edits made after a successful transaction.
    std::vector<AssetReference> editedAfterApply{planCandidate};
    RebindPlan guardedUndo;
    Require(resolver.BuildRebindPlan(editedAfterApply, guardedUndo));
    Require(resolver.ApplyRebindPlan(editedAfterApply, guardedUndo));
    editedAfterApply[0].assetGuid = "caller-edited-after-commit";
    Require(!resolver.UndoRebindPlan(editedAfterApply, guardedUndo));
    Require(editedAfterApply[0].assetGuid == "caller-edited-after-commit");

    // Already-current references produce an explicit no-op plan.
    std::vector<AssetReference> alreadyCurrent{stale};
    RebindPlan noOpPlan;
    Require(resolver.BuildRebindPlan(alreadyCurrent, noOpPlan));
    Require(noOpPlan.status == RebindPlanStatus::NoChanges);
    Require(noOpPlan.entries.empty());
    Require(resolver.ApplyRebindPlan(alreadyCurrent, noOpPlan));
    Require(resolver.UndoRebindPlan(alreadyCurrent, noOpPlan));

    // A file may change without advancing the Registry generation. Applying a
    // previously reviewed plan must re-hash the live object and reject stale bytes.
    const auto alternateForContent = std::find_if(registry.GetAssets().begin(), registry.GetAssets().end(),
        [](const AssetRecord& asset) { return asset.relativePath.filename() == "alternate.bin"; });
    Require(alternateForContent != registry.GetAssets().end());
    AssetReference contentPlanCandidate{"retired-content-guid", AssetType::Unknown,
        "Assets/old-alternate.bin", alternateForContent->metadata.sha256};
    std::vector<AssetReference> contentPlanReferences{contentPlanCandidate};
    RebindPlan changedContentPlan;
    Require(resolver.BuildRebindPlan(contentPlanReferences, changedContentPlan));
    Require(changedContentPlan.status == RebindPlanStatus::Ready);
    Write(root / "Assets" / "alternate.bin", "changed-after-plan-preview");
    Require(!resolver.ApplyRebindPlan(contentPlanReferences, changedContentPlan));
    Require(changedContentPlan.status == RebindPlanStatus::StaleAsset);
    Require(contentPlanReferences[0].assetGuid == contentPlanCandidate.assetGuid);
    Require(contentPlanReferences[0].lastKnownRelativePath == contentPlanCandidate.lastKnownRelativePath);
    Write(root / "Assets" / "alternate.bin", "alternate-payload");

    // Restoring the captured bytes makes a fresh plan safe to apply.
    RebindPlan restoredContentPlan;
    Require(resolver.BuildRebindPlan(contentPlanReferences, restoredContentPlan));
    Require(restoredContentPlan.status == RebindPlanStatus::Ready);
    Require(resolver.ApplyRebindPlan(contentPlanReferences, restoredContentPlan));
    Require(contentPlanReferences[0].assetGuid == alternateForContent->id);
    Require(contentPlanReferences[0].lastKnownRelativePath == alternateForContent->relativePath);

    // A v4 project index is upgraded in place without discarding its legacy
    // records; the generated ProjectId is then stable across subsequent scans.
    const auto legacyRoot = root.parent_path() / "gplatform-asset-reference-legacy-index";
    std::filesystem::remove_all(legacyRoot, cleanup);
    std::filesystem::create_directories(legacyRoot / "Assets");
    Write(legacyRoot / "Assets" / "legacy.bin", "legacy-payload");
    {
        std::ofstream legacyIndex(legacyRoot / ".gplatform-assets", std::ios::binary | std::ios::trunc);
        Require(static_cast<bool>(legacyIndex));
        legacyIndex << "# GPLATFORM_ASSET_INDEX 4\n";
    }
    AssetRegistry migratedRegistry;
    Require(migratedRegistry.Scan(legacyRoot, "Assets"));
    const auto migratedSnapshot = migratedRegistry.CaptureSnapshot();
    Require(migratedSnapshot->registryNamespace.IsValid());
    Require(migratedSnapshot->assets.size() == 1);
    AssetRegistry migratedAgain;
    Require(migratedAgain.Scan(legacyRoot, "Assets"));
    Require(migratedAgain.CaptureSnapshot()->registryNamespace == migratedSnapshot->registryNamespace);
    {
        std::ifstream migratedIndex(legacyRoot / ".gplatform-assets", std::ios::binary);
        std::string versionLine;
        Require(static_cast<bool>(std::getline(migratedIndex, versionLine)));
        Require(versionLine == "# GPLATFORM_ASSET_INDEX 5");
    }
    std::filesystem::remove_all(legacyRoot, cleanup);

    std::filesystem::remove_all(root, cleanup);
    return 0;
}
