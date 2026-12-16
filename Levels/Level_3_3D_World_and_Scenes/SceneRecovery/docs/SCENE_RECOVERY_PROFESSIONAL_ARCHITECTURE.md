# Scene Recovery — Professional Architecture & Delivery Blueprint
## GPlatform · Level 3 · System 35

> **Document type:** architecture assessment, target-state specification, implementation roadmap and acceptance contract.  
> **Assessment baseline:** repository `main`, inspected on 2026-12-16.  
> **Canonical owner:** `Levels/Level_3_3D_World_and_Scenes/SceneRecovery/`  
> **Status rule:** this document is a plan and audit. Items marked *planned* or *needs verification* are not claims of implementation.

---

## 1. Executive definition

Scene Recovery is the scene/world durability and disaster-recovery subsystem. Its responsibility is to ensure that a valid scene can be recovered after an interrupted save, corrupt primary file, invalid serialized data, destructive editor operation, process crash, or loss of a recent working state.

A production-grade implementation must provide more than “write a backup file and load it.” It must define a verifiable recovery protocol with:

- deterministic checkpoint identity and ordering;
- durable, crash-consistent writes;
- strict format/version and schema validation;
- integrity verification before deserialization is trusted;
- isolated staging and atomic publication into the live world;
- recovery-point discovery, retention, pruning and restore history;
- explicit policies for corruption, missing assets, unsupported components and partial damage;
- observability, diagnostics, metrics and actionable reports;
- bounded resource usage and predictable performance on large worlds;
- fault-injection, crash-simulation, compatibility and stress tests;
- clear ownership boundaries with Scene Manager, World Persistence, Differential Scene Snapshots, Asset Management and Editor Undo/Redo.

The system must never silently discard user data, silently skip unsupported scene data, or report a successful recovery when only a partial or unverified restore occurred.

## 2. What exists today — verified from the inspected source

### 2.1 Current module layout

- `README.md`: module authority, responsibilities, dependency direction and ownership boundaries.
- `include/GPlatform/Scene/SceneRecoverySystem.hpp`: current public API and implementation (header-based).
- `tests/SceneRecoverySystemTests.cpp`: focused executable tests.
- `docs/SCENE_RECOVERY.md`: current behavioral/operational contract.
- Root `CMakeLists.txt`: registers `GPlatformSceneRecoveryTests` when `GPLATFORM_BUILD_TESTS` is enabled.

There is no separate SceneRecovery implementation source file or standalone module CMake target in the inspected module layout. The current implementation is concentrated in a single header and is coupled to the public World Persistence API.

### 2.2 Implemented behavior visible in code

1. **Live-world validation**
   - non-zero and unique entity IDs;
   - non-empty entity names;
   - finite transform position and rotation;
   - finite, non-zero transform scale;
   - non-empty model, material and texture asset GUIDs;
   - audio source ID uniqueness/non-empty values and basic audio parameter ranges;
   - supported actor-kind enum values;
   - hierarchy validation through `WorldHierarchyManager`.

2. **Checkpoint creation**
   - validates the world before saving;
   - creates the configured backup directory;
   - generates a timestamp-based `.gscene` filename for recovery points;
   - delegates serialization and disk save to `WorldPersistenceSystem`.

3. **Checkpoint validation**
   - loads into an isolated temporary `World`;
   - validates the staged world without intentionally replacing the live world.

4. **Transactional recovery approach**
   - loads a candidate into a staging world;
   - validates the staged world;
   - only then move-assigns the staged world into the destination;
   - attempts to preserve the destination EventBus pointer.

5. **Primary plus backup fallback**
   - tries the primary path first;
   - enumerates regular `.gscene` files in the backup directory;
   - sorts backup candidates by filesystem modification time, newest first;
   - tries candidates until one restores successfully;
   - returns attempted candidate paths and the selected checkpoint on success.

6. **Current automated test scenarios**
   - invalid entity metadata and transform values;
   - checkpoint creation and successful transactional restore;
   - corrupt checkpoint rejection without replacing the destination;
   - corrupt primary fallback to a valid backup.

### 2.3 What these facts do not prove

The inspected module does **not** by itself establish that the following are implemented:

- automatic periodic or event-triggered checkpoint scheduling;
- automatic pre-operation checkpointing across every destructive editor command;
- crash-recovery startup orchestration;
- durable checkpoint catalogue/manifest;
- cryptographic authentication or tamper resistance;
- content hashes and end-to-end verification for every asset dependency;
- retention, quotas, deduplication or safe pruning;
- asynchronous/background checkpoint writing;
- multi-process or multi-thread coordination and locking;
- recovery UI, preview, diff, user choice or restore history;
- recovery from individual damaged entities/components;
- migration of old checkpoint schemas across releases;
- power-loss testing or filesystem durability guarantees;
- telemetry, performance budgets or large-world stress evidence.

These are gaps in the inspected SceneRecovery module, not necessarily proof that no related capability exists elsewhere in GPlatform. Before implementation, reuse and integrate existing authoritative systems rather than creating duplicates.

---

## 3. Assessment — strengths and risks

### Strengths

- Clear ownership: Scene Recovery owns recovery semantics; Scene Manager owns lifecycle/orchestration; World Persistence owns serialization; Differential Scene Snapshots owns differential history.
- Uses the existing versioned persistence route rather than inventing a second scene file format.
- Validates before checkpoint creation and before publishing a restored world.
- Uses staging to prevent parse/validation failures from corrupting the live world.
- Provides primary-first, newest-backup fallback.
- Includes real tests for the core happy path and selected corruption paths.
- Root CMake already contains a dedicated test target.

### High-priority engineering risks to address

| Priority | Finding | Why it matters | Required action |
|---|---|---|---|
| P0 | Recovery commit uses move assignment followed by EventBus restoration inside a try block. | If publication or post-move work throws, the strong all-or-nothing guarantee must be proven, not assumed. | Define a no-throw commit/swap contract or a rollback-safe publication transaction; test injected commit failures. |
| P0 | Backup ordering relies on filesystem modification time. | Timestamps can collide, be changed, have coarse resolution, or be unreliable after copying/restoring files. | Add a durable monotonic sequence and stable checkpoint ID in a validated manifest; use timestamps only as secondary metadata. |
| P0 | Candidate enumeration accepts every regular `.gscene` in the directory. | Unrelated files, stale formats, symlinks/reparse points, hostile or oversized files may enter the recovery path. | Use a managed catalogue, strict path policy, file-size limits, regular-file and symlink policy, and format preflight. |
| P0 | No explicit recovery storage quotas/retention policy are implemented here. | Backup growth can exhaust disk space; automatic cleanup can also destroy the only good recovery point. | Implement policy-driven retention with protected latest-known-good points and prune only after verifying alternatives. |
| P1 | Validation covers a limited set of component types/fields. | Invalid values can survive in components not currently inspected. | Move validation toward registered component validators/codecs and schema-level invariants. |
| P1 | Asset GUID non-emptiness is checked, but resolvability/version/content integrity is not shown here. | A recovered scene may load while meshes, materials, textures or audio are missing or changed. | Integrate Asset Reference Resolution and dependency manifests; report missing/mismatched dependencies distinctly. |
| P1 | Recovery result is relatively small and mostly string/path based. | The editor cannot reliably present structured reasons, severity, timing, partial status or remediation. | Introduce stable error codes, structured candidate reports, metrics and recovery session IDs. |
| P1 | No scheduler/automatic integration is visible in this module. | Users may have to remember to create checkpoints manually. | Integrate with Scene Manager and destructive command boundaries using explicit policy hooks. |
| P1 | No concurrency or cross-process coordination is visible. | Simultaneous saves, editor instances or background recovery may race. | Add per-scene serialization/locking and cancellation-safe job coordination. |
| P2 | Single header owns validation, file discovery, orchestration and restore. | Compile-time coupling and maintenance complexity grow as features are added. | Split into focused headers/source files while keeping one public module API. |
| P2 | Current tests do not demonstrate power-loss, disk-full, permission, race, large-world or compatibility scenarios. | Core safety guarantees remain under-tested. | Expand unit, integration, fault-injection, stress and recovery-drill suites. |

---

## 4. Target architecture

### 4.1 Core design principles

1. **No data loss by default:** never overwrite the only known-good recovery point; never prune before a replacement is verified.
2. **Validate before trust:** inspect envelope, format, size, checksums and schema before publishing data.
3. **Stage, then publish:** all parsing, migrations, dependency checks and validation happen away from the live world.
4. **Atomic publication:** the live scene changes at one well-defined commit boundary; failed publication leaves the prior world intact.
5. **One source of truth:** use World Persistence for scene serialization; use Differential Scene Snapshots for deltas; do not fork either implementation.
6. **Deterministic recovery:** stable IDs and sequence numbers determine ordering; wall-clock time is descriptive metadata.
7. **Explicit degradation:** partial recovery is a separate outcome requiring an explicit policy and a detailed report, never silently labelled full success.
8. **Bounded operation:** enforce file-size, entity-count, component-count, memory, time and storage budgets.
9. **Observable operation:** every checkpoint and recovery attempt is traceable through structured IDs, result codes and timings.
10. **Backward compatibility:** define format versions, migrations and rollback behavior before changing persisted data.

### 4.2 Logical component model

```text
Scene Manager / Editor Command Boundary
                 |
        Recovery Orchestrator
                 |
   +-------------+-------------------+
   |             |                   |
Checkpoint   Recovery Catalogue   Recovery Policy
Scheduler    & Manifest Store     & Retention
   |             |                   |
   +-------------+-------------------+
                 |
         Recovery Storage Layer
                 |
   Envelope / Hash / Version / Limits
                 |
       World Persistence System
                 |
       Isolated Staging World
                 |
   Component + Hierarchy + Asset Validation
                 |
        Recovery Commit Transaction
                 |
          Live World / EventBus
```

The diagram describes responsibilities, not a claim that these components currently exist.

### 4.3 Ownership and dependency rules

- **SceneRecovery** owns checkpoint catalogue semantics, recovery policy, candidate selection, recovery orchestration, recovery reports and the commit protocol.
- **WorldPersistence** remains the sole authority for scene serialization/deserialization and persistence format codecs.
- **SceneManager** owns scene lifecycle and invokes recovery at the correct lifecycle boundary.
- **DifferentialSceneSnapshots** owns in-memory/differential snapshot chains and reconstruction; it is not a replacement for durable recovery points.
- **AssetReferenceResolution / Asset Registry** owns asset identity and resolution. Scene Recovery consumes its public API.
- **Command execution / Undo-Redo** owns command history. Scene Recovery may create safety checkpoints at command transaction boundaries but must not duplicate undo history.
- **Foundation Job System / File System abstractions** should be reused for background jobs and I/O where their contracts support the required guarantees.

No lower-level module may depend upward on SceneRecovery. Same-level dependencies must be documented and acyclic.

---

## 5. Required capabilities for the professional target

### 5.1 Checkpoint lifecycle

- manual checkpoint on demand;
- automatic checkpoint before destructive operations;
- configurable periodic checkpoints while a scene is dirty;
- checkpoint on clean shutdown and recovery-aware startup;
- checkpoint after a successful major save or before schema migration;
- cancellation and shutdown coordination;
- checkpoint reason/source metadata (manual, autosave, pre-operation, pre-migration, crash-session);
- stable scene ID, project ID, checkpoint ID, parent ID, sequence number, creation time and engine/schema version;
- save result distinguishes durable success, ordinary success, cancellation and failure.

### 5.2 Durable storage protocol

Use a managed recovery directory with a versioned manifest/catalogue. A checkpoint publication sequence should be:

1. Validate the source world.
2. Allocate a unique checkpoint ID and monotonic sequence.
3. Serialize through World Persistence to a temporary file in the same volume.
4. Flush file contents according to the platform's supported durability contract.
5. Re-open and validate the written artifact (envelope, size, checksum, schema and load validation).
6. Atomically publish/rename the checkpoint into its final immutable name.
7. Update the catalogue using its own atomic-write protocol.
8. Only after a verified replacement exists may retention consider older points.

The implementation must document Windows filesystem semantics and explicitly state which guarantees are provided for process crash versus sudden power loss. Never claim stronger durability than the implementation can guarantee.

### 5.3 Checkpoint envelope and manifest

Recommended metadata fields:

- magic/signature and envelope version;
- checkpoint UUID;
- project UUID and stable scene UUID;
- monotonic sequence number;
- parent checkpoint ID (optional);
- creation timestamp in UTC;
- application build and scene schema version;
- serializer/codec registry version;
- payload byte length;
- cryptographic digest (e.g. SHA-256) for corruption detection;
- optional authenticated MAC/signature when a real key-management design exists;
- component type inventory and asset dependency inventory;
- checkpoint reason and source operation;
- compression algorithm/version if compression is enabled.

A checksum detects accidental corruption; it does not authenticate an attacker-controlled file. Authentication requires a defined trust/key model.

### 5.4 Validation pipeline

Validation must be layered and report each stage:

1. path and file policy;
2. file existence, regular-file status and size budget;
3. envelope/magic/version;
4. payload length and checksum;
5. schema and migration availability;
6. bounded deserialization;
7. entity identity and uniqueness;
8. component codec availability and component-specific invariants;
9. transform, hierarchy and reference invariants;
10. asset dependency resolution and optional content verification;
11. application-level scene invariants;
12. final staged-world readiness.

Validation must avoid unbounded allocations and reject malformed counts, lengths, recursion depth and unsupported required component types.

### 5.5 Recovery candidate selection

- primary scene first when policy says it is eligible;
- then catalogue-managed checkpoints ordered by monotonic sequence;
- optional user-selected checkpoint;
- optional last-known-good checkpoint;
- optional pre-operation checkpoint;
- never trust directory order or timestamp alone;
- record every attempted candidate, stage, error code and duration;
- do not mutate the live world while evaluating candidates.

A policy must specify whether a valid but older primary is preferred over a newer backup. The default should preserve the documented primary-first behavior unless a product-level policy explicitly chooses otherwise.

### 5.6 Transactional restore

The restore transaction must guarantee:

- destination remains unchanged during read/parse/validation;
- staged world owns all temporary allocations and resources;
- asset dependencies are resolved or explicitly classified;
- event subscriptions and runtime-owned services have defined rebinding semantics;
- world identity and generation counters are updated consistently;
- observers receive a single coherent recovery/scene-replaced event after commit;
- commit is no-throw or has a tested rollback mechanism;
- failure before commit leaves destination unchanged;
- failure during publication cannot strand the application with a half-replaced world.

Do not preserve an EventBus pointer merely as a raw pointer without documenting its lifetime and ownership. Prefer a stable service binding/rebind contract owned by the world lifecycle layer.

### 5.7 Retention and storage management

Policies should support:

- maximum checkpoint count;
- maximum total bytes;
- minimum age before pruning;
- keep-last-N;
- keep hourly/daily/weekly milestones;
- protect last-known-good;
- protect pre-destructive-operation points until operation success is confirmed;
- protect checkpoints currently being read;
- no pruning while a write or restore transaction is active;
- report reclaimable bytes before deletion;
- prune only verified, unreferenced checkpoints;
- handle disk-full and permission failures without deleting the only valid point.

Retention defaults must be configurable per project and have safe conservative defaults.

### 5.8 Asset and dependency recovery

A scene checkpoint is not fully useful if its referenced assets have disappeared or changed. The target system should:

- extract stable asset references through the authoritative dependency extractor;
- record asset GUID, type, expected version/revision and content digest when available;
- verify reference resolution before commit;
- distinguish missing asset, wrong type, version mismatch and corrupt content;
- support a read-only recovery report listing missing dependencies;
- never silently replace missing assets with arbitrary assets;
- allow explicit user-approved remapping through the asset-management system;
- keep asset package restoration outside SceneRecovery ownership.

### 5.9 Recovery UX and diagnostics

The editor-facing consumer should be able to show:

- primary scene status;
- available recovery points, timestamps, reasons and sizes;
- validation status and readable issue summaries;
- preview metadata (scene name, entity count, asset summary) without mutating the live scene;
- candidate comparison and selection;
- explicit full versus partial recovery outcomes;
- progress, cancellation and retry;
- exportable recovery report;
- “open recovered copy” or “restore into current session” as distinct actions where supported.

The UI belongs to the owning editor/UI module; the recovery engine must remain UI-independent.

### 5.10 Performance and scalability

Measure and set budgets for:

- checkpoint latency by scene size;
- serialization throughput;
- validation throughput;
- restore latency;
- peak temporary memory;
- catalogue scan time;
- storage growth per hour of editing;
- background I/O impact on editor responsiveness.

Use background work only where the source world can be captured consistently. A background thread must not traverse a mutating ECS world without a documented snapshot/read-lock/change-journal contract. Reuse existing ECS synchronization and job infrastructure.

---

## 6. Recommended module file plan

Keep all SceneRecovery-owned files inside this module. Do not create duplicate recovery implementations in SceneManager, WorldPersistence or the root tests directory.

### 6.1 Proposed public headers

| Proposed path | Responsibility |
|---|---|
| `include/GPlatform/Scene/SceneRecoverySystem.hpp` | Stable façade/API; preserve compatibility where practical. |
| `include/GPlatform/Scene/SceneRecoveryTypes.hpp` | IDs, enums, policies, result objects and structured error codes. |
| `include/GPlatform/Scene/SceneRecoveryPolicy.hpp` | Checkpoint cadence, retention and candidate-selection policy types. |
| `include/GPlatform/Scene/SceneRecoveryCatalogue.hpp` | Catalogue query and checkpoint metadata contracts. |
| `include/GPlatform/Scene/SceneRecoveryValidator.hpp` | Layered validation interface and structured reports. |
| `include/GPlatform/Scene/SceneRecoveryStorage.hpp` | Storage abstraction and durable publication contract. |
| `include/GPlatform/Scene/SceneRecoveryScheduler.hpp` | Scheduling contract and lifecycle triggers. |
| `include/GPlatform/Scene/SceneRecoveryTransaction.hpp` | Staging, commit and rollback contract. |

### 6.2 Proposed implementation sources

| Proposed path | Responsibility |
|---|---|
| `src/SceneRecoverySystem.cpp` | Public orchestration and compatibility façade implementation. |
| `src/SceneRecoveryCatalogue.cpp` | Manifest read/write, indexing and candidate enumeration. |
| `src/SceneRecoveryValidator.cpp` | Layered world and checkpoint validation. |
| `src/SceneRecoveryStorage.cpp` | Temporary files, flush, atomic publication, path safety and size limits. |
| `src/SceneRecoveryScheduler.cpp` | Periodic and event-triggered checkpoint scheduling. |
| `src/SceneRecoveryTransaction.cpp` | Staged-world commit and rollback-safe publication. |
| `src/SceneRecoveryRetention.cpp` | Retention decisions, safe pruning and quota accounting. |
| `src/SceneRecoveryDiagnostics.cpp` | Structured diagnostics, timing and recovery reports. |

Split files only when implementation is ready; do not add empty stubs or placeholder classes.

### 6.3 Proposed tests

| Proposed path | Required scenarios |
|---|---|
| `tests/SceneRecoveryValidationTests.cpp` | Every registered component validator, hierarchy, IDs, malformed data and asset references. |
| `tests/SceneRecoveryStorageTests.cpp` | Atomic publication, interrupted writes, disk full, permission denied, truncated files, path attacks. |
| `tests/SceneRecoveryCatalogueTests.cpp` | Stable ordering, duplicate IDs, stale/malformed manifests, missing checkpoint files. |
| `tests/SceneRecoveryTransactionTests.cpp` | Commit success, commit fault injection, EventBus/service rebinding, destination preservation. |
| `tests/SceneRecoveryRetentionTests.cpp` | Count/byte limits, protected checkpoints, concurrent readers, prune failure. |
| `tests/SceneRecoveryCompatibilityTests.cpp` | Older schema versions, migrations, unsupported required codecs. |
| `tests/SceneRecoveryIntegrationTests.cpp` | SceneManager lifecycle, destructive commands, asset resolution and application startup. |
| `tests/SceneRecoveryStressTests.cpp` | Large worlds, many checkpoints, repeated recovery and bounded memory/time. |
| `tests/SceneRecoveryFaultInjectionTests.cpp` | Failure at every persistence/publication stage and process-restart recovery drills. |

The existing `SceneRecoverySystemTests.cpp` should be retained during transition and either expanded or split without losing its current scenarios.

### 6.4 Proposed documentation

- `docs/SCENE_RECOVERY.md`: concise user/developer operational contract; update when behavior changes.
- `docs/SCENE_RECOVERY_PROFESSIONAL_ARCHITECTURE.md`: this target-state blueprint and delivery plan.
- `docs/RECOVERY_FORMAT.md`: envelope, manifest, versioning and migration contract once implemented.
- `docs/RECOVERY_FAILURE_MATRIX.md`: failure modes, expected behavior and diagnostic codes.
- `docs/RECOVERY_PERFORMANCE_BUDGETS.md`: measured budgets and benchmark method once baselines exist.

### 6.5 Build integration

The root CMake currently registers a test executable that compiles the module's test source and includes the module headers. A future source-based implementation should introduce a module-owned CMake target, for example `GPlatformSceneRecovery`, and link it to the existing authoritative WorldPersistence/ECS/Hierarchy targets.

Before adding a target:
- inspect existing target names and public include contracts;
- avoid duplicate compilation of header-only implementations;
- avoid circular dependencies;
- keep Level 3 dependency direction acyclic;
- link the tests against the module target rather than relying on broad root include paths;
- preserve current build options and platform policy.

Do not change root CMake merely to create an empty target.

---

## 7. Delivery roadmap — implementation order

### Phase 0 — contract and safety audit

- map actual WorldPersistence durability, format version, serializer limits and atomic-save behavior;
- inspect ECS World move/swap guarantees and EventBus ownership/lifetime;
- inspect SceneManager lifecycle and all destructive command entry points;
- inspect DifferentialSceneSnapshots, AssetReferenceResolution and DependencyExtraction public APIs;
- define stable error codes, checkpoint identity and compatibility constraints.

**Exit gate:** approved dependency map, failure matrix and explicit commit guarantee.

### Phase 1 — close correctness gaps in current synchronous core

- introduce stable checkpoint IDs and monotonic sequence numbers;
- strengthen path/file validation and candidate filtering;
- return structured candidate-attempt reports;
- formalize no-throw commit or rollback-safe publication;
- broaden component validation through registered validators;
- add file-size and deserialization resource limits;
- test EventBus and runtime service rebinding.

**Exit gate:** all current tests pass plus fault-injected transaction and malformed-input tests.

### Phase 2 — durable catalogue and safe storage

- add a versioned catalogue/manifest;
- add payload digest verification and metadata validation;
- publish checkpoints via temp-write, flush, verify and atomic rename;
- handle interrupted catalogue writes and orphaned checkpoint files;
- add quota-aware retention with protected points.

**Exit gate:** crash/restart tests show either the old valid catalogue or the new valid catalogue, never an accepted partial state.

### Phase 3 — automatic lifecycle integration

- add policy-driven scheduler;
- hook pre-destructive checkpoints into SceneManager/command transactions;
- integrate dirty-state and shutdown coordination;
- ensure only one checkpoint job per scene/sequence can publish at a time;
- support cancellation without leaving a published partial artifact.

**Exit gate:** integration tests cover editor lifecycle and destructive-operation failure paths.

### Phase 4 — asset-aware recovery and diagnostics

- verify asset dependencies using authoritative asset systems;
- distinguish missing assets from invalid scene structure;
- expose preview metadata and detailed recovery reports;
- add exportable diagnostics and structured timing.

**Exit gate:** missing/changed assets are reported accurately and no silent substitution occurs.

### Phase 5 — scale, resilience and release hardening

- add large-world and long-session stress tests;
- measure performance and memory budgets;
- test disk exhaustion, permission changes, process termination and repeated recovery;
- validate schema migration across supported releases;
- document recovery drills and operational support procedure.

**Exit gate:** all release criteria in Section 10 are evidenced by tests and measurements.

---

## 8. Required failure behavior matrix

| Failure | Required behavior |
|---|---|
| Primary missing | Try eligible catalogue checkpoints; report primary missing. |
| Primary truncated/corrupt | Reject before commit; continue to next candidate. |
| Unsupported schema | Use a registered migration if available; otherwise reject with a stable code. |
| Unknown required component codec | Reject full recovery; never silently omit required data. |
| Optional component unavailable | Only allow omission if schema explicitly marks it optional and policy permits it; report it. |
| Missing asset | Block full recovery or enter explicit user-approved partial-recovery flow. |
| Checksum mismatch | Reject candidate and continue fallback. |
| Disk full during checkpoint | Keep existing valid checkpoints; report failure; do not prune as a hidden workaround. |
| Permission denied | Preserve prior data and report actionable path/permission context. |
| Process termination during checkpoint | On restart, ignore incomplete temporary artifacts and use the last verified published checkpoint. |
| Manifest corrupt | Rebuild only from independently verifiable checkpoint envelopes; report catalogue reconstruction. |
| Commit failure | Preserve prior live world; no half-published world. |
| Concurrent checkpoint request | Serialize, coalesce or reject deterministically; never race writes for the same scene identity. |
| Retention failure | Keep extra checkpoints; report quota pressure rather than risking data loss. |
| All candidates invalid | Leave destination unchanged and return complete attempt report. |

---

## 9. API direction (illustrative contract, not current API)

The final API should expose policy and structured reports rather than proliferating string-based overloads. Names below are design examples and must be reconciled with existing project naming conventions.

- `CreateCheckpoint(world, request, policy) -> CheckpointResult`
- `ValidateCheckpoint(checkpointId/path, options) -> ValidationResult`
- `ListRecoveryPoints(sceneId) -> RecoveryPointList`
- `PreviewRecovery(checkpointId) -> RecoveryPreview`
- `Recover(destination, checkpointId, options) -> RecoveryResult`
- `RecoverWithFallback(destination, sceneId, policy) -> RecoveryResult`
- `PruneRecoveryPoints(sceneId, retentionPolicy) -> RetentionResult`
- `GetRecoveryDiagnostics(sessionId) -> RecoveryDiagnostics`

All operations should be cancellable where meaningful, use stable error codes, and expose progress without requiring UI dependencies. Async APIs must define object lifetime, cancellation, thread affinity and world snapshot consistency.

---

## 10. Release acceptance criteria

Scene Recovery should not be labelled production-ready until all applicable criteria are evidenced:

### Correctness and safety
- [ ] A failed validation never mutates the live destination.
- [ ] A failed commit preserves the previous live world.
- [ ] Primary-first and backup selection order is deterministic.
- [ ] Every selected checkpoint is identified by stable ID and verified digest.
- [ ] No required component is silently dropped.
- [ ] Missing or changed assets are reported before commit.
- [ ] Retention never deletes the only verified recovery point.
- [ ] Temporary/orphan files are handled safely after restart.

### Persistence and compatibility
- [ ] Checkpoint and manifest formats are versioned.
- [ ] Supported migrations are tested with real historical fixtures.
- [ ] Atomic publication guarantees are documented for supported filesystems.
- [ ] Corrupt, truncated, oversized and maliciously malformed inputs are bounded and rejected.
- [ ] Checksum and optional authentication semantics are clearly distinguished.

### Integration and operations
- [ ] SceneManager and destructive editor operations invoke the recovery contract correctly.
- [ ] Startup recovery is deterministic and observable.
- [ ] UI can list, preview, select and explain recovery points without owning recovery logic.
- [ ] Structured logs/diagnostics identify every recovery session and candidate attempt.
- [ ] Cancellation and shutdown do not leave inconsistent state.

### Quality and performance
- [ ] Unit, integration, fault-injection, compatibility and stress suites exist.
- [ ] Performance and memory budgets are measured on representative large scenes.
- [ ] No duplicate authoritative implementation exists elsewhere.
- [ ] Build and tests are executed and their actual results recorded before claiming verification.

---

## 11. Explicit non-goals and boundaries

SceneRecovery should **not** become:
- a second scene serializer;
- a second asset registry or asset package manager;
- a replacement for DifferentialSceneSnapshots;
- a replacement for Undo/Redo or command history;
- a UI-owned backup implementation;
- a generic whole-project backup system unless a separate product-level contract is approved;
- a silent repair tool that guesses missing data.

Where a capability belongs to another module, integrate through its public API and keep ownership there.

---

## 12. Immediate recommended next work

The most valuable next implementation increment is **Phase 0 followed by Phase 1**, not a large feature expansion. In particular, prove the restore commit guarantee, replace timestamp-only ordering with stable checkpoint sequencing, validate candidates against strict storage policy, and broaden validation through the component codec registry.

These are foundational safety requirements. Scheduling, UI and retention should be built on top of them, not before them.

## 13. Repository and execution constraints

- Canonical repository: `https://github.com/melissaslimane2020/GPlatform`.
- Target branch: `main` only. Do not create, switch to, merge from or push to another branch.
- Keep SceneRecovery-owned additions under `Levels/Level_3_3D_World_and_Scenes/SceneRecovery/`.
- Do not create parallel authoritative implementations or duplicate tests elsewhere.
- Never trigger, rerun, dispatch or otherwise start GitHub Actions/workflows. Workflow execution is manual and controlled by the repository owner.
- Do not claim a build, test, runtime check, crash test or visual validation unless it was actually performed.
- Do not mark planned files/capabilities as implemented until real code is integrated and tested.
- Preserve the existing module ownership and level dependency rules.

---

## 14. Audit conclusion

The current System 35 is a useful synchronous foundation: it validates several world invariants, writes durable-format checkpoints through WorldPersistence, stages candidates before restore, and falls back from a corrupt primary to backups. Its current test suite covers the essential path and selected failures.

It is **not yet demonstrated as a complete production-grade recovery platform**. The most important missing or unproven areas are commit atomicity under failure, stable checkpoint catalogue/ordering, storage durability and quotas, comprehensive registered-component and asset validation, lifecycle automation, concurrency, detailed diagnostics, compatibility migration and fault-injection/performance evidence.

The professional path is to harden the safety core first, then add durable catalogue/retention, lifecycle automation, asset-aware recovery, editor presentation and resilience testing. This preserves GPlatform's modular architecture while turning Scene Recovery into a dependable data-protection system rather than a collection of backup helpers.
