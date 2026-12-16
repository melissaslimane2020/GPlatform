# Project Management System — Official Architecture Audit & Professional Roadmap
# نظام إدارة المشاريع — التدقيق المعماري الرسمي وخارطة الطريق الاحترافية

**Repository:** `melissaslimane2020/GPlatform`  
**Canonical module:** `Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/`  
**Target branch:** `main`  
**Document status:** Architecture assessment and implementation specification  
**Audit baseline:** Repository contents read from `main` on 2026-12-16  
**Scope note:** This document is based on the module README, its four public headers, four implementation files, and the visible project persistence integration test. It is a source-level assessment, not a claim that a Windows build, runtime session, or every integration path was executed.

---

## 1. Executive assessment

Project Management is the durable project-workspace and lifecycle authority of GPlatform. It is not merely a project-name dialog or a folder creator. It should be the reliable control plane that creates, opens, validates, saves, recovers, upgrades, and coordinates the editable project document while delegating specialized responsibilities to their owning systems.

The current module already has a meaningful foundation:

- A versioned `.gproj` project manifest (current schema version 2).
- Project identity and start-content references.
- Project creation/open/close/save operations.
- Coordinated persistence for the manifest, Timeline document, and asset index.
- A recovery service with Timeline and Scene snapshots.
- A revision-aware Timeline autosave helper.
- Validation against absolute paths and parent-directory traversal in project-relative manifest references.
- Temporary-file manifest writes, read-back validation, backup creation, and replacement.
- Integration tests that exercise persistence, recovery, dependency resolution, export, tampering, cancellation, and rollback scenarios.

**Overall verdict:** this is a solid persistence-oriented foundation, but the visible module is not yet a complete enterprise-grade project lifecycle system. The highest-priority gap is not adding many UI buttons; it is establishing a robust project-session model, a genuinely transactional multi-document save/recovery protocol, clear ownership boundaries, lifecycle orchestration, observable error reporting, and a complete verification matrix.

Do not describe planned work below as implemented until the relevant code is integrated and verified.

## 2. What this system owns — and what it must not own

### 2.1 Canonical responsibilities

ProjectManagement owns:

1. Project identity and lifecycle: create, open, close, switch, validate, and project session state.
2. The authoritative project manifest and its schema/version migration.
3. Project-level settings and startup references.
4. Project document coordination: the manifest plus the project-owned references to Scene, Timeline, and asset data.
5. Project-specific save coordination, dirty-state aggregation, autosave policy, and recovery orchestration.
6. Project validation, health diagnostics, repair suggestions, and project-level migration.
7. Project-specific tests and developer documentation.

### 2.2 Explicit ownership boundaries

The existing module README establishes these boundaries. Preserve them:

| Capability | Authoritative owner | ProjectManagement relationship |
|---|---|---|
| Project identity, manifest, project lifecycle | This module | Owns |
| Project documents and project recovery | This module | Owns and coordinates |
| Asset Registry / asset identity index | Dedicated Level 2 Asset Registry module | Consumes its public API |
| Asset import pipeline | Dedicated Level 2 Asset Import Pipeline | Consumes its public API |
| Media Library | Level 2 MediaLibrary module | Does not duplicate it |
| Durable asset-reference resolution | Level 2 AssetReferenceResolution module | Consumes its public API |
| Scene runtime and Scene serialization | Scene subsystem | Coordinates project-owned Scene references and recovery |
| Timeline editing/runtime/serialization | Level 8 Timeline Engine | Coordinates project-owned Timeline references and recovery |
| Cooking, distributable packaging, export integrity | Level 6 GamePackagingAndCooker | Must not reimplement or absorb it |
| Build orchestration | Top-level CMake | Module exposes its target/tests to the existing build |

**Non-negotiable architecture rule:** no parallel authoritative implementation. ProjectManagement must not grow a second Asset Registry, Media Library, Timeline Engine, or package cooker. Integrate by stable public contracts.

## 3. Current repository contents inspected

The following files were visible in the canonical module at the audit baseline:

### Public headers

- `include/GPlatform/Project/ProjectManifest.hpp`
- `include/GPlatform/Project/ProjectManager.hpp`
- `include/GPlatform/Project/ProjectDocument.hpp`
- `include/GPlatform/Project/ProjectRecoveryService.hpp`

### Implementations

- `src/Project/ProjectManifest.cpp`
- `src/Project/ProjectManager.cpp`
- `src/Project/ProjectDocument.cpp`
- `src/Project/ProjectRecoveryService.cpp`

### Tests and documentation

- `tests/ProjectPersistenceTests.cpp`
- `README.md`

The inspected module directory exposed only the above README, include, src, and tests entries. No module-local CMake file, dedicated API/architecture specification, migration guide, or separate test suites were visible in that directory listing. Build registration may be performed by parent/root CMake; verify that in the build system before adding any new target.

## 4. Current implementation — verified from source

### 4.1 ProjectManifest

The manifest currently contains:

- Schema version (current version 2; loader accepts version 1 and current version).
- Project ID.
- Unicode project name.
- Startup Scene relative path.
- Asset directory relative path.
- Startup Timeline relative path.

Persistence uses UTF-8 conversion, a temporary file, a read-back validation step, a backup of the previous manifest, and Windows replacement semantics using `MoveFileExW`. The loader maps supported fields and rejects missing essential identity/name/asset/timeline values.

### 4.2 ProjectManager

The manager currently exposes:

- `Create`
- `Open`
- `Save`
- `SetStartTimeline`
- `Close`
- `IsOpen`
- `GetManifest`
- `GetManifestPath`
- `GetRootDirectory`

Creation establishes the Assets and Scenes directories, generates a GUID, writes the manifest, and creates the startup Scene. Opening validates the manifest and checks that Scene, asset-directory, and Timeline references are safe relative paths. A failed manifest load does not replace the existing active manager state.

### 4.3 ProjectDocument

The coordinator currently saves/loads a project manifest, Timeline document, and asset index. Its load path constructs candidate objects and validates them before publishing candidate state to the caller. Its save path creates a Timeline backup, saves the Timeline, scans assets, updates the startup Timeline reference, and saves the manifest; it attempts to roll the Timeline back on later failure.

This is useful coordination, but it must not yet be called a fully atomic transaction across all persisted project data. See the critical gaps below.

### 4.4 Recovery and autosave

The recovery service currently stores Timeline recovery under:

`.gplatform/recovery/timeline.autosave.gtimeline`

and Scene recovery under:

`.gplatform/recovery/scene.autosave.gscene`.

It supports existence checks, Timeline autosave by revision, Scene snapshots, individual restore/discard operations, asset-index refresh, and a coordinated project-state restore entry point.

The visible autosave helper is Timeline-revision based. The source does not demonstrate a complete project-wide background autosave scheduler, save queue, retention policy, or crash-recovery decision UI.

### 4.5 Visible test coverage

The single visible integration test covers a broad set of scenarios, including:

- Unicode project creation and reopening.
- Manifest save and previous-generation backup.
- Failed open preserving the active project.
- Coordinated manifest/Timeline/asset-index save and load.
- Asset dependency extraction, traversal rejection, missing references, and cycles.
- Package cooking/extraction and SHA-256 integrity rejection.
- Asynchronous export progress, cancellation, and preservation of an earlier valid package.
- Recovery snapshots and coordinated recovery.
- Rollback expectations and restoration of stable asset identities.

This is valuable integration coverage. However, one large test executable is difficult to diagnose and maintain; split it into focused suites while retaining an end-to-end scenario.

---

## 5. Critical gaps and risks to resolve

The items below are source-level findings or capabilities not demonstrated by the inspected files. Treat them as audit findings to verify and close, not as proof that no related implementation exists elsewhere in the repository.

### P0 — correctness, durability, and data-loss prevention

1. **Project creation is not visibly all-or-nothing.** If manifest creation succeeds but startup Scene creation fails, the method returns false after leaving some project files/directories behind. Add staged creation in a temporary sibling directory and publish only after all required initial files validate.
2. **Multi-document save is not a true atomic transaction.** Timeline rollback is attempted, but the asset index may already have changed if a later manifest save fails. Introduce a transaction journal or staged generation directory covering every project-owned artifact being committed.
3. **Recovery publication needs stronger atomicity.** The current restore method validates candidates first, but publishes Timeline and Scene sequentially. If a later publication fails, earlier state may already have changed. Add a single session-state commit boundary or rollback-capable publication.
4. **Filesystem durability must be explicit.** Flush/close is not equivalent to guaranteeing durable bytes across power loss. Define platform-specific durable-write semantics, directory metadata handling, and documented guarantees.
5. **Path validation must include canonical filesystem identity.** Lexical checks are necessary but insufficient when symlinks, junctions, reparse points, case-folding, or race conditions are involved. Validate canonical paths at use time and defend against time-of-check/time-of-use changes.
6. **Manifest validation should be strict.** Define duplicate-key behavior, unknown-field policy, required-field matrix per schema version, ID format validation, string/path limits, malformed Unicode behavior, and deterministic error codes.
7. **Project open should validate startup references and project health.** The manager currently validates path shape; the project document loader validates Timeline and asset scan. Ensure startup Scene existence/parse validity and all required references are validated in a single open pipeline before switching sessions.
8. **Recovery files need integrity and generation metadata.** Add schema version, project ID, snapshot generation, source revision, timestamp, content digest, and compatibility checks so a recovery file from another project or an older schema cannot be silently restored.

### P1 — professional lifecycle and operational completeness

9. **Project session orchestration:** explicit states such as Closed, Opening, OpenClean, OpenDirty, Saving, Recovering, Closing, and Failed; enforce legal transitions.
10. **Dirty-state aggregation:** track manifest, Scene, Timeline, project settings, asset metadata, and other project-owned documents independently. Never infer clean state from only one document revision.
11. **Save coordination:** serialize saves, prevent overlapping conflicting writes, support cancellation only before commit, expose progress, and preserve the last known-good generation.
12. **Autosave policy:** configurable interval, debounce, minimum change threshold, idle scheduling, disk-space guard, pause/resume, per-document snapshots, bounded retention, and explicit user recovery choices.
13. **Close/switch workflow:** unsaved-change decision, save failure handling, cancellation, resource release, and safe project switching without losing the currently active project.
14. **Project validation/repair:** report missing startup Scene/Timeline, missing assets, invalid references, stale index, incompatible manifest, corrupt recovery snapshots, and permission/disk errors. Repairs must be previewable and reversible.
15. **Structured diagnostics:** replace opaque boolean-only failure surfaces with typed result/error codes and contextual diagnostics; preserve convenience bool wrappers only where required by existing callers.
16. **Concurrency contract:** document owner-thread rules, thread safety, locks/queues, background I/O boundaries, cancellation semantics, and lifetime guarantees.
17. **Resource and storage controls:** available-space checks, maximum file/path limits, symlink policy, permission handling, large-project performance, and bounded memory use.
18. **Observability:** structured logs, operation IDs, durations, byte counts, save/recovery generation IDs, and actionable diagnostic reports. Never log secrets or sensitive file contents.

### P2 — advanced studio capabilities

19. Project templates and starter layouts (empty, 2D, 3D, cinematic, sample project) with versioned template manifests.
20. Project settings profiles, feature flags, platform targets, startup content selection, and project metadata.
21. Project dashboard: recent projects, pinned projects, search, last-opened metadata, health status, and safe removal from recent list (not deletion).
22. Project duplication/relocation with GUID policy, reference rewriting, collision detection, and rollback.
23. Project migration assistant with dry-run, impact report, backups, progress, and reversible migration.
24. Collaboration-readiness contracts: file ownership, lock/lease abstraction, conflict detection, and future remote collaboration boundaries. Do not claim real-time collaboration until implemented.
25. Extensible project metadata/custom settings with namespaced schemas and validation, without allowing plugins to bypass project integrity rules.

---

## 6. Recommended target architecture

Adopt a modular monolith with explicit interfaces and one project-session coordinator. Do not introduce microservices for this native desktop engine module.

### 6.1 Proposed internal components

```text
ProjectManagement/
├── README.md
├── PROJECT_MANAGEMENT_SYSTEM_ARCHITECTURE_AND_ROADMAP.md
├── include/GPlatform/Project/
│   ├── ProjectTypes.hpp
│   ├── ProjectManifest.hpp
│   ├── ProjectManifestValidator.hpp
│   ├── ProjectManifestMigrator.hpp
│   ├── ProjectManager.hpp
│   ├── ProjectSession.hpp
│   ├── ProjectSessionState.hpp
│   ├── ProjectDocument.hpp
│   ├── ProjectSaveCoordinator.hpp
│   ├── ProjectTransaction.hpp
│   ├── ProjectRecoveryService.hpp
│   ├── ProjectAutosaveScheduler.hpp
│   ├── ProjectHealthChecker.hpp
│   ├── ProjectDiagnostics.hpp
│   ├── ProjectSettings.hpp
│   ├── ProjectTemplate.hpp
│   └── IProjectStorage.hpp
├── src/Project/
│   ├── ProjectManager.cpp
│   ├── ProjectManifest.cpp
│   ├── ProjectManifestValidator.cpp
│   ├── ProjectManifestMigrator.cpp
│   ├── ProjectSession.cpp
│   ├── ProjectDocument.cpp
│   ├── ProjectSaveCoordinator.cpp
│   ├── ProjectTransaction.cpp
│   ├── ProjectRecoveryService.cpp
│   ├── ProjectAutosaveScheduler.cpp
│   ├── ProjectHealthChecker.cpp
│   ├── ProjectDiagnostics.cpp
│   ├── ProjectSettings.cpp
│   ├── ProjectTemplate.cpp
│   └── ProjectStorageWin32.cpp
├── tests/
│   ├── ProjectManifestTests.cpp
│   ├── ProjectManifestMigrationTests.cpp
│   ├── ProjectManagerTests.cpp
│   ├── ProjectSessionTests.cpp
│   ├── ProjectSaveTransactionTests.cpp
│   ├── ProjectRecoveryTests.cpp
│   ├── ProjectAutosaveTests.cpp
│   ├── ProjectPathSecurityTests.cpp
│   ├── ProjectHealthTests.cpp
│   ├── ProjectFailureInjectionTests.cpp
│   └── ProjectManagementIntegrationTests.cpp
└── docs/
    ├── ARCHITECTURE.md
    ├── MANIFEST_FORMAT.md
    ├── SAVE_AND_RECOVERY.md
    ├── ERROR_CATALOG.md
    └── MIGRATION_POLICY.md
```

This is a target structure, not a direction to create empty placeholder files. Add each file only when its real responsibility is implemented and integrated. Preserve existing public APIs or provide compatibility adapters and migration notes.

### 6.2 Dependency flow

```text
Editor UI / Application Shell
          |
          v
    ProjectSession
          |
          +--> ProjectManager / Manifest Validator / Migrator
          |
          +--> ProjectSaveCoordinator
          |       |
          |       +--> ProjectTransaction / Storage
          |       +--> Scene public API
          |       +--> Timeline public API (Level 8)
          |       +--> Asset Registry public API (Level 2)
          |
          +--> ProjectRecoveryService / Autosave Scheduler
          |
          +--> ProjectHealthChecker / Diagnostics
```

Rules:

- UI calls project-session use cases; it does not write project files directly.
- ProjectSession owns active-session transitions and dirty-state aggregation.
- ProjectSaveCoordinator orchestrates the save; ProjectTransaction owns commit/rollback mechanics.
- Storage abstracts atomic write, replace, backup, canonical path checks, and platform durability.
- Scene, Timeline, Asset Registry, import, Media Library, and packaging remain owned by their own modules.
- No dependency from lower-level systems back into ProjectManagement.
- Same-level dependencies must use documented public APIs and remain acyclic.

---

## 7. Core data contracts

### 7.1 Project manifest

Keep `.gproj` human-inspectable and deterministic. Define a formal schema with:

- `schema_version`
- `project_id` (stable GUID/UUID)
- `project_name`
- `created_at_utc`, `modified_at_utc`
- `minimum_gplatform_version`, `last_saved_gplatform_version`
- `startup_scene`
- `startup_timeline`
- `asset_directory`
- `project_settings` or a versioned settings reference
- optional namespaced extension metadata

Do not change the on-disk format casually. Add a migration from every supported previous version, and retain fixtures for historical manifests. Decide whether version 1 compatibility is permanent or has a documented removal window.

### 7.2 Typed operation results

Introduce a result contract that can distinguish at least:

- InvalidArgument
- ProjectNotOpen
- ManifestNotFound
- UnsupportedSchema
- MigrationRequired
- InvalidManifest
- UnsafePath
- MissingStartupScene
- MissingStartupTimeline
- AssetIndexFailure
- PermissionDenied
- DiskFull
- IoFailure
- ConcurrentModification
- SaveInProgress
- Cancelled
- RecoveryUnavailable
- RecoveryCorrupt
- IntegrityMismatch
- CommitFailed
- RollbackFailed

Each failure should include a stable code, safe human-readable message, operation context, and optional remediation. Avoid swallowing every exception into an indistinguishable false result at public boundaries.

### 7.3 Project session

The session should expose immutable snapshots to readers and controlled commands to mutate state. Include:

- Project identity and canonical root.
- Current lifecycle state.
- Manifest generation.
- Per-document dirty/revision state.
- Last successful save timestamp and generation.
- Active save/recovery operation.
- Project health summary.
- Current compatibility/migration status.

---

## 8. Save transaction and crash-consistency design

The save pipeline is the most important architectural improvement.

### Required sequence

1. Acquire a project-session save lease; reject or queue conflicting writes.
2. Capture immutable candidate snapshots and their source revisions.
3. Validate all candidate documents and all referenced project-relative paths.
4. Stage every output in a new transaction generation under `.gplatform/transactions/<id>/`.
5. Flush and close staged files; read them back and verify schema and digest.
6. Write a transaction journal describing intended replacements, old generation, new generation, and checksums.
7. Commit using a single generation-pointer/manifest switch where feasible; otherwise use a recoverable journal with deterministic replay/rollback.
8. Verify the committed generation and update in-memory saved revisions only after commit succeeds.
9. Retain the previous known-good generation according to a bounded retention policy.
10. Emit a structured save result and diagnostics.

### Invariants

- A failed save never destroys the last known-good project generation.
- No document is marked clean until the transaction commit is verified.
- A crash at any commit step is recoverable by journal replay.
- Repeating recovery is idempotent.
- Cancellation is honored before the irreversible commit point; after that point, finish or roll back safely.
- All referenced paths remain within the canonical project root under the declared symlink/reparse-point policy.
- The asset index and manifest generation must agree.
- No partially published export/package is created by this module; packaging remains Level 6.

---

## 9. Recovery and autosave specification

Implement recovery as a first-class project service, not a single snapshot file.

### Snapshot metadata

Every recovery snapshot should include:

- Project ID and project schema version.
- Document type and document ID.
- Source document revision.
- Snapshot generation and parent generation.
- UTC timestamp.
- Content size and cryptographic digest.
- GPlatform build/version compatibility metadata.
- Recovery format version.

### Autosave behavior

- Autosave all supported dirty project documents, not Timeline alone.
- Use debounce plus maximum interval to avoid writing on every tiny edit.
- Run background serialization only from immutable snapshots; apply engine state changes on their owning thread.
- Support pause/resume during modal operations, project closing, migration, or low-disk conditions.
- Keep a configurable bounded number/size/age of snapshots.
- Never overwrite a valid recovery generation until the new snapshot is verified.
- Surface recovery candidates at project open with preview metadata and explicit Restore / Keep Current / Discard actions.
- Preserve separate recovery per project and per document.
- Add deterministic cleanup rules; never delete the only valid recovery snapshot.

---

## 10. Project health, validation, and repair

Add a health checker that returns structured findings grouped by severity:

- **Fatal:** project cannot safely open or save.
- **Error:** required document/reference is missing or corrupt.
- **Warning:** stale index, unsupported optional feature, orphaned data, or version mismatch.
- **Info:** optimization or cleanup opportunity.

Validation should cover:

- Manifest schema and project identity.
- Startup Scene and Timeline existence and parse validity.
- Canonical project root and path traversal/symlink policy.
- Asset index integrity and stable IDs.
- Broken asset references through AssetReferenceResolution.
- Project settings compatibility.
- Recovery snapshot integrity and project identity.
- Writable directories and available storage.
- Unsupported engine/project version combinations.

Repairs must be explicit, previewable, logged, and reversible. Never silently delete user data to make a project appear healthy.

---

## 11. UI and user workflow requirements

The UI belongs to the appropriate Editor UI module; ProjectManagement supplies use cases and state.

Required user journeys:

1. **New Project:** choose location/name/template; validate path and writable space; preview folder layout; create transactionally.
2. **Open Project:** recent/search/browse; inspect compatibility and health; validate before replacing active session.
3. **Switch Project:** handle dirty state; save/discard/cancel; release previous session only after the next session is ready.
4. **Save:** show saved/dirty state, progress, cancellation boundary, and precise failure reason.
5. **Autosave/Recovery:** disclose last snapshot time; show candidate revisions; preview before restore.
6. **Project Settings:** name, startup Scene/Timeline, asset directory policy, platform targets, and metadata.
7. **Project Health:** list findings, affected files, severity, and safe repair actions.
8. **Migration:** dry-run report, backup confirmation, progress, and post-migration validation.
9. **Recent Projects:** pin, remove from recent list, reveal folder, and detect moved/missing projects. Removing from recent must never delete the project directory.

Accessibility requirements: keyboard navigation, clear focus, screen-reader labels where supported, localization-ready strings, RTL layout readiness, and non-color-only status indicators.

---

## 12. Security and reliability requirements

- Treat project manifests, paths, imported metadata, and project files as untrusted input.
- Enforce canonical-root containment at every filesystem operation, not only at initial open.
- Define a symlink/junction/reparse-point policy and test it on Windows.
- Avoid following links outside the project root during scans, recovery, migration, and cleanup.
- Limit manifest/document sizes and recursion depth.
- Detect duplicate IDs and path collisions.
- Use cryptographic hashes for integrity, not as a substitute for authorization.
- Never execute project content merely because a project was opened.
- Keep plugin/custom metadata namespaced and schema-validated.
- Avoid logging secrets, credentials, or file contents.
- Preserve user files on all failed validation, save, migration, and repair operations.

---

## 13. Testing strategy and acceptance gates

Split the current broad integration test into focused suites. Retain at least one true end-to-end project lifecycle test.

### Required test groups

1. Manifest parsing, deterministic serialization, malformed input, Unicode, duplicate/unknown fields, size limits.
2. Version migration from every supported historical schema.
3. Project creation rollback at every failure point.
4. Project open and switch: failed candidate leaves active project unchanged.
5. Save transaction: injected failure before/after every stage; last-good generation survives.
6. Recovery: corrupted, stale, foreign-project, incompatible, duplicate, and interrupted snapshots.
7. Autosave: debounce, revision changes, cancellation, retention, low disk, and concurrent edits.
8. Path security: traversal, absolute paths, symlinks, junctions, reparse points, case collisions, and TOCTOU scenarios.
9. Health checker: each finding category and repair rollback.
10. Concurrency: save vs close, save vs autosave, open vs recovery, duplicate save requests.
11. Large projects: many files, large documents, slow storage, and bounded memory.
12. End-to-end: create → edit Scene/Timeline → save → close → reopen → verify identity/revisions → simulate interruption → recover.

### Acceptance criteria

A release candidate is not complete until:

- Every public operation returns actionable typed errors.
- Failed create/open/save/migrate/recover never corrupts the previous valid project.
- Save/recovery are idempotent and crash-consistent under injected failures.
- All path-security tests pass on supported Windows configurations.
- Schema migrations are tested against checked-in fixtures.
- Dirty state is correct for every owned document.
- No module duplicates Asset Registry, Media Library, Timeline, or packaging ownership.
- Build registration and tests are integrated into the existing CMake hierarchy.
- Tests are actually executed in the supported Windows/MSVC environment before claiming build/runtime success.

**Verification honesty:** do not report a build, test, runtime, UI, or performance check as passed unless it was actually executed and its result recorded. Do not use GitHub Actions as a substitute for source-level verification or user-authorized testing.

---

## 14. Implementation roadmap — dependency ordered

### Phase 0 — establish the contract

- Document public API, ownership boundaries, manifest schema, error model, and supported platform assumptions.
- Inspect parent/root CMake registration and confirm the current module target/test wiring.
- Capture baseline test/build evidence where the supported Windows environment is available.
- Record compatibility impact for every public API change.

**Exit gate:** no ambiguity about ownership, schema, or dependency direction.

### Phase 1 — harden the current foundation (P0)

- Strict manifest validation and deterministic serialization.
- Transactional project creation.
- Canonical path and reparse-point validation.
- Typed error/result contracts.
- Startup Scene/Timeline validation before session publication.
- Failure-injection tests for every current persistence stage.

**Exit gate:** failed create/open leaves no partial project and never replaces the active session.

### Phase 2 — ProjectSession and lifecycle (P1)

- Add explicit session state machine.
- Add dirty-state aggregation for manifest, Scene, Timeline, and asset metadata.
- Add safe close/switch workflows and immutable snapshots.
- Add operation IDs, progress, cancellation contract, and structured diagnostics.

**Exit gate:** project lifecycle is controlled by one coordinator and UI cannot bypass it.

### Phase 3 — transaction-based save (P0)

- Add storage abstraction and transaction journal.
- Stage and verify a complete project generation.
- Commit with generation pointer or deterministic recoverable journal.
- Add rollback/replay and crash-point injection.

**Exit gate:** no failed save can damage the last known-good generation.

### Phase 4 — complete recovery/autosave (P1)

- Add project/document snapshot metadata and integrity.
- Add background scheduler and retention policy.
- Add recovery discovery/preview/restore workflow.
- Add atomic multi-document recovery publication.

**Exit gate:** recovery works across process interruption and cannot apply foreign/stale snapshots silently.

### Phase 5 — health, repair, and migration (P1/P2)

- Health checker and diagnostic report.
- Manifest migration framework and dry-run.
- Reversible repair operations.
- Project settings and templates.

**Exit gate:** incompatible or damaged projects produce clear, actionable reports and safe migration paths.

### Phase 6 — production optimization and UX integration

- Recent-project index, large-project performance, storage diagnostics.
- Editor UI integration and accessibility/localization.
- Stress, soak, concurrency, and fault-injection tests.
- Publish developer documentation and compatibility policy.

**Exit gate:** production release criteria and support diagnostics are met.

---

## 15. Recommended additional deliverables

Create these only when implemented, not as empty placeholders:

- `ProjectManagement/docs/ARCHITECTURE.md` — component and dependency contracts.
- `ProjectManagement/docs/MANIFEST_FORMAT.md` — formal `.gproj` schema and examples.
- `ProjectManagement/docs/SAVE_AND_RECOVERY.md` — transaction, crash recovery, autosave, retention.
- `ProjectManagement/docs/ERROR_CATALOG.md` — stable error codes and user remediation.
- `ProjectManagement/docs/MIGRATION_POLICY.md` — schema compatibility and migration lifecycle.
- `ProjectManagement/tests/ProjectFailureInjectionTests.cpp` — deterministic failure at each persistence stage.
- `ProjectManagement/tests/ProjectPathSecurityTests.cpp` — canonical path, symlink, junction, and traversal coverage.
- `ProjectManagement/tests/ProjectSessionTests.cpp` — lifecycle and dirty-state transitions.

Do not add duplicate package export/cooker files here. Do not move Timeline implementation into this module. Do not add a second asset index implementation.

---

## 16. Definition of Done

ProjectManagement can be called production-grade only when all of the following are true:

- It has one authoritative project-session coordinator.
- Project creation, opening, saving, switching, closing, migration, and recovery have explicit state transitions.
- The manifest has a formal versioned schema and tested migrations.
- Saves are transactional across all project-owned persisted documents.
- Crash recovery is deterministic, integrity-checked, idempotent, and user-controlled.
- Autosave covers all supported dirty project documents.
- Every path operation enforces the documented canonical-root security policy.
- Project health and repair are actionable and reversible.
- Public APIs have typed failures and structured diagnostics.
- Ownership boundaries with Asset Registry, Asset Import, Media Library, Scene, Timeline, Asset Reference Resolution, and Level 6 packaging are respected.
- Focused unit, integration, failure-injection, security, concurrency, and large-project tests pass in the supported environment.
- Documentation, compatibility guarantees, and verification evidence are maintained with the code.

## 17. Final recommendation

Prioritize **correctness and data safety before feature breadth**. The best path to an exceptional Project Management system is:

1. Harden the manifest and path validation.
2. Make project creation and save truly transactional.
3. Introduce ProjectSession as the single lifecycle authority.
4. Complete multi-document autosave and crash recovery.
5. Add health diagnostics and reversible migrations.
6. Integrate a polished editor workflow on top of stable use cases.
7. Prove reliability through failure injection, security, concurrency, and large-project tests.

This roadmap deliberately favors a dependable native project system over premature microservices, speculative collaboration features, or UI-only functionality.
