# Asset Reference Resolution

## نظام حل مراجع الأصول

This directory is the single authoritative home for GPlatform's Asset Reference Resolution system.

## Ownership

- Public API: `include/GPlatform/Project/AssetReferenceResolver.hpp`
- Shared durable identity contract: `include/GPlatform/Project/AssetReference.hpp` (consumed by AssetRegistry, Scene and Timeline).
- Implementation: `src/AssetReferenceResolver.cpp`
- Tests: `tests/AssetReferenceResolutionTests.cpp`

No second resolver implementation or system-owned source, test, or documentation copy may live elsewhere in the repository. Other systems may consume this module through its public API.

## Responsibilities

- Resolve durable asset references by persistent GUID first.
- Validate expected asset type and verified SHA-256 content identity.
- Resolve safe legacy path references where the current registry confirms the same identity.
- Recover moved or renamed assets only through a matching verified content digest and expected type.
- Reject absolute paths, traversal paths, and resolved files outside the configured asset directory.
- Report missing, ambiguous, unsafe, type-mismatched, and content-mismatched references distinctly.
- Rebind a reference's GUID, path, and digest only after an unambiguous successful resolution.
- Validate batches without mutating their input references.

## Implemented resolution contract (2026-12-17)

The resolver now implements and tests the following behavior:

- Existing enum values retain their original numeric order; precise statuses were appended for malformed/unavailable hashes, invalid root context, and I/O failures.
- A configured project root and asset root must already exist, canonicalize successfully, and remain nested. Invalid configuration returns `InvalidRegistryContext`.
- SHA-256 input is validated as exactly 64 hexadecimal characters and normalized to lowercase before comparison.
- A present GUID is authoritative by default. A type conflict returns `TypeMismatch`; a digest conflict returns `ContentMismatch`; neither silently falls through to a different asset.
- Path recovery and digest recovery are independently controlled by `ResolutionPolicy`. Recovery after a conflicting existing GUID is disabled by default and requires explicit opt-in.
- Digest recovery reports `TypeMismatch` when matching bytes exist only under an incompatible asset type, and preserves `Ambiguous` when multiple valid assets share the digest.
- Batch validation captures one immutable Registry snapshot and uses its generation and GUID/path/SHA-256 indexes for every item; it does not mutate input references. The overload accepting `BatchValidationOptions` reports synchronous per-item progress and observes an atomic cancellation flag between items. Completed results are retained and every unprocessed item is explicitly returned as `Cancelled`, with the same snapshot generation.
- Every project receives a stable `ProjectId`, persisted in `.gplatform-assets` index format v5 and copied into immutable Registry snapshots. Existing v4 indexes are upgraded in place while preserving their asset records; the generated identity is reused on later scans. Unknown or malformed index versions fail closed rather than silently rotating project identity.
- New `AssetReference` values can carry a `RegistryNamespace`. A populated namespace must match the active project's identity or resolution returns `NamespaceMismatch`. Empty namespaces are treated as legacy references only when `ResolutionPolicy::allowLegacyNamespace` is enabled; successful `ResolveAndRebind()` writes the active namespace into the reference.
- Resolution results expose the Registry generation used. The Registry snapshot owns copied records and indexes, so its record pointers remain valid while the snapshot is retained.

The ordinary `Resolve()` result remains a path-bearing preflight result and does not itself eliminate TOCTOU. Consumers that need to read the resolved asset must use `OpenResolvedAsset()` and retain the returned `SecureAssetHandle`; reopening `AssetRecord::relativePath` later discards the guarantee. The secure adapter is Windows-specific, matching the currently supported GPlatform runtime toolchain. The Registry snapshot, batch digest index, Windows secure-handle adapter, and persisted project namespace identity are implemented. The canonical `AssetReference` value is shared from `include/GPlatform/Project/AssetReference.hpp` by Scene components, Timeline clips and the resolver. `ProjectDocument::RebindAssetReferences()` now builds and applies one `RebindPlan` over those actual owners, then persists every supplied Scene and Timeline document through `ProjectFileTransactionStore`. `UndoLastAssetRebind()` validates the exact transaction file set and supports post-restart restoration. The legacy AssetRegistry reference-returning APIs remain unsuitable for concurrent retention across Scan/Clear; new concurrent consumers should use CaptureSnapshot().


## Resolution diagnostics and provenance (2026-12-17)

Every `AssetReferenceResolution` now carries structured diagnostics and decision provenance:

- `diagnostics` contains a stable diagnostic code, severity, concise reason, and actionable recovery guidance. A result emits one primary diagnostic for its final status.
- `provenance.path` identifies the successful strategy (`Guid`, `LegacyPath`, or `ContentSha256`); rejected and unresolved decisions are distinguishable from a successful match.
- `provenance.attemptedPaths` preserves the ordered strategies actually attempted. For example, a stale GUID followed by a legacy path fallback and then content recovery records that decision trail rather than only the final status.
- Provenance records the Registry generation and project namespace captured for the decision, requested GUID/path/digest, matched GUID/path/digest when a unique asset was selected, and candidate count.
- SHA-256 evidence is normalized to lowercase when valid. Invalid input is retained as supplied in the evidence field so diagnostics can explain malformed references.
- `OpenResolvedAsset()` refreshes the primary diagnostic when secure-open verification fails (including post-scan content changes), while retaining the original resolution route and snapshot provenance.
- Batch cancellation produces an explicit cancellation diagnostic and keeps the same Registry generation and namespace for processed and unprocessed entries.

The diagnostic message is intended for logs and tooling; callers should branch on the stable diagnostic code rather than parse message text. Recovery guidance is advisory and never overrides `ResolutionPolicy` or automatically rebinds an ambiguous result.


## Rebind plans and transactional apply/undo (2026-12-17)

`BuildRebindPlan()` captures one immutable Registry snapshot and produces a read-only preview for every input reference. The plan retains the source reference array, the snapshot generation and namespace, per-item resolution evidence, and only the unambiguous changes that would be applied.

- The default is all-or-nothing: any unresolved or ambiguous reference blocks application. Callers must explicitly pass `allowPartial=true` to permit applying only the resolved subset.
- `ApplyRebindPlan()` verifies that the active Registry instance, generation, and project namespace still match the plan and that the complete caller-owned reference array is unchanged at the field level from the captured source values. A stale snapshot or intervening caller edit rejects the operation without changing the array.
- Application is staged in a full copy and committed with a vector swap only after all validation and allocations complete. The plan retains both the original and applied images for rollback.
- `UndoRebindPlan()` restores the exact original reference array only while the current array still matches the transaction's applied image. It refuses to overwrite edits made after commit.
- Reapplying an already applied plan is rejected without destroying its undo state. No-op plans are represented explicitly and can be applied/undone safely.

This transaction currently operates on the in-memory `std::vector<AssetReference>` supplied by the owning system. It does not claim to persist arbitrary serialized references to disk, update external documents, or atomically replace files; those operations must be implemented by the owning persistence adapter and can use this plan as its validated change set.

## Dependencies

The resolver consumes the Asset Registry public API and its verified content metadata. The registry remains an independent Level 2 system; this module does not duplicate its index or GUID storage.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
