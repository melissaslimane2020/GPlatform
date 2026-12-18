# Geometry Undo/Redo — Architecture, Gap Analysis & Professional Roadmap

**System:** GeometryUndoRedo (System 42)  
**Level:** Level 4 — 3D Content Creation and Editing  
**Status:** Architecture specification and implementation roadmap; not a claim that planned capabilities already exist.  
**Canonical ownership:** `Levels/Level_4_3D_Content_Creation_and_Editing/GeometryUndoRedo/`  
**Public target:** `GPlatform::GeometryUndoRedo`

---

## 1. Executive purpose

GeometryUndoRedo is the authoritative history and transactional-reversal foundation for geometry-editing operations in GPlatform. It must make every supported geometry edit predictable, reversible, safe, testable, and scalable.

The intended system is substantially more than a pair of Undo/Redo buttons. It is the state-history service through which geometry-changing tools record completed work, validate transitions, restore prior states, coordinate grouped operations, and preserve the editor's relevant context.

It must ultimately support professional modeling workflows across vertex, edge, face, object, topology, sculpting, transform, attribute, and geometry-data operations. The implementation must remain truthful about which operation families are actually integrated.

### Why this system is foundational

Without a reliable history contract, higher-level editing tools cannot safely promise non-destructive workflows. A destructive topology operation, sculpt stroke, multi-object edit, or automated geometry command must either commit a valid reversible change or leave the previous state intact.

The system therefore directly affects:
- Mesh Editing and modeling tools.
- Sculpting and brush-based geometry workflows.
- Topology operators and mesh repair.
- Transform and component-selection workflows.
- Character and asset editing tools built on Level 4 geometry.
- Higher-level editor UI, automation, and production workflows that invoke geometry tools.

The system must not become a second scene-history implementation. Scene-wide object creation/deletion, hierarchy, world state, and scene lifecycle remain owned by Level 3. GeometryUndoRedo owns geometry-edit history and exposes explicit contracts for coordination with scene-level transactions.

---

## 2. Audited current baseline

The following statements are based on the source files inspected in the repository at the time this document was authored.

### 2.1 Existing implementation

| Area | Current observed behavior |
|---|---|
| Public API | `UndoRedoStack` in `UndoRedoStack.hpp` |
| Implementation | `UndoRedoStack.cpp` |
| History representation | In-memory vector of before/after `Mesh` value snapshots |
| Commit | Records a before and after mesh state |
| Undo | Copies the previous snapshot into a temporary mesh, then publishes it with a no-throw swap; cursor moves only after success |
| Redo | Copies the next after snapshot into a temporary mesh, then publishes it with a no-throw swap; cursor moves only after success |
| Redo invalidation | A new commit after Undo truncates the abandoned redo suffix |
| Capacity | Configurable entry count; default 128 |
| Capacity overflow | Oldest history entry is erased after a prepared command is published; capacity bounds entry count, not retained bytes |
| Disabled history | Capacity zero causes Commit to return without recording |
| Clear | Clears entries and resets the cursor |
| State coverage | Mesh name, vertex data, normals, faces, edges, indices, component selections, and selection mode are documented as snapshot content |
| Build | Standalone static CMake target with public alias `GPlatform::GeometryUndoRedo` |
| Tests | Standalone test executable covering snapshot round-trips, branch invalidation, capacity, disabled history, clear, long sequences, large-mesh retention, and injected allocation failures in Commit/Undo/Redo |
| Root integration | Root CMakeLists adds the GeometryUndoRedo subdirectory |

The current public API is intentionally small:
- `Commit(const Mesh& before, const Mesh& after)`
- `Undo(Mesh& mesh)`
- `Redo(Mesh& mesh)`
- `CanUndo()`
- `CanRedo()`
- `Size()`
- `Capacity()`
- `Clear()`

### 2.2 What the current implementation does not claim

The existing documentation correctly identifies these as not implemented by the current module:
- Delta or compressed history.
- Persistent history serialization.
- Atomic transactions across multiple objects.
- Automatic editor command/tool wiring.

The current API also does not expose named actions, nested/grouped operations, multi-branch history navigation, operation metadata, transaction rollback, history inspection, memory budgets, or a dedicated recovery protocol.

A standalone CMake target and unit test do not prove that all geometry editing tools call the history API. Integration must be established and tested explicitly.

### 2.3 Current test coverage

The existing test verifies:
- Empty history behavior.
- One commit followed by Undo and Redo.
- Restoration of representative mesh data and component selection.
- Redo-branch truncation after a new commit.
- Bounded entry count and oldest-entry eviction.
- Capacity zero.
- Clear/reset behavior.

This is a useful baseline, not a complete professional acceptance suite. The test's equality helper compares selected mesh fields; future tests must cover every authoritative field in the canonical geometry model and its invariants.

---

## 3. Gap analysis and required outcomes

Priority meanings:
- **P0 — Correctness:** required before broad production integration.
- **P1 — Core professional workflow:** required for dependable everyday editing.
- **P2 — Scale and advanced workflows:** required for large scenes and advanced users.
- **P3 — Optional advanced capability:** implement only when justified by product requirements.

| Gap | Risk | Priority | Required outcome |
|---|---|---:|---|
| No transaction boundary | Partial edits can leave inconsistent state | P0 | Begin/commit/rollback with strong failure guarantees |
| Full snapshots only | High memory use for large meshes | P1 | Hybrid full snapshots, deltas, and checkpoints |
| No operation metadata | History is opaque to users and tools | P1 | Stable IDs, labels, type, target, timestamp, and cost metadata |
| No multi-object atomic edit | Partial success across selected objects | P0 | One transaction commits or rolls back all participating objects |
| No tool integration proof | Undo may not reverse actual editor operations | P0 | Instrumented integration tests for every supported tool family |
| No operation grouping | One logical user gesture may require many Undo steps | P1 | Explicit groups and scoped transactions |
| No persistent history | History is lost on process exit | P2 | Versioned, optional history persistence |
| No memory budget | Entry count does not bound memory use | P1 | Byte budget, eviction policy, metrics |
| No corruption/recovery contract | Invalid snapshots can damage active state | P0 | Validation, atomic restore, recovery behavior |
| No stable element identity contract | Topology changes invalidate index-only references | P1 | Stable IDs or explicit remapping for affected references |
| No concurrency policy | Background jobs may race editor state | P0 | Single-writer policy, synchronization, cancellation rules |
| No performance suite | Regressions remain invisible | P1 | Large-mesh benchmarks and latency/memory budgets |
| No public history inspection | UI cannot build a useful history panel | P2 | Read-only history query API |
| No branch model | Alternative editing paths cannot be retained | P3 | Optional branching history after linear history is robust |

---

## 4. Target architecture

The design should evolve incrementally while preserving the current public API where practical.

### 4.1 Architectural layers

1. **Edit Command Contract** — describes an operation, its target, validation, execution, reversal, and metadata.
2. **Transaction Manager** — owns begin, commit, rollback, grouping, and multi-target atomicity.
3. **History Controller** — owns cursor semantics, command ordering, undo/redo, capacity, and history queries.
4. **State Capture Service** — captures and restores canonical geometry state.
5. **Snapshot Strategy** — selects full snapshots, deltas, or checkpoints based on operation characteristics and measured cost.
6. **Validation and Integrity Service** — validates preconditions, postconditions, IDs, references, topology invariants, and state compatibility.
7. **History Storage** — optionally serializes versioned history records and checkpoints.
8. **Editor Integration Adapter** — connects editor tools to the public API without coupling the core library to UI widgets.
9. **Diagnostics and Metrics** — reports memory use, capture time, apply time, validation failures, and evictions.

The core module must remain usable without a running editor UI.

### 4.2 Suggested source layout

The following is a target layout, not a claim that these files already exist. Add files only when their responsibility is implemented and covered by tests.

```text
GeometryUndoRedo/
├── CMakeLists.txt
├── README.md
├── include/GPlatform/Modeling/Geometry/
│   ├── UndoRedoStack.hpp                 # Existing compatibility API
│   ├── GeometryHistory.hpp               # High-level history contract
│   ├── GeometryEditCommand.hpp            # Command interface and metadata
│   ├── GeometryEditTransaction.hpp        # Transaction contract
│   ├── GeometryHistoryEntry.hpp           # Immutable history record
│   ├── GeometryHistoryCursor.hpp          # Cursor and navigation state
│   ├── GeometryStateSnapshot.hpp          # Canonical captured state
│   ├── GeometryDelta.hpp                  # Reversible sparse changes
│   ├── GeometryHistoryPolicy.hpp          # Capacity and budget policy
│   ├── GeometryHistoryMetrics.hpp         # Read-only metrics
│   ├── GeometryHistoryValidator.hpp       # State and transition validation
│   └── GeometryHistoryStorage.hpp        # Optional persistence interface
├── src/
│   ├── UndoRedoStack.cpp
│   ├── GeometryHistory.cpp
│   ├── GeometryEditTransaction.cpp
│   ├── GeometryStateSnapshot.cpp
│   ├── GeometryDelta.cpp
│   ├── GeometryHistoryValidator.cpp
│   ├── GeometryHistoryPolicy.cpp
│   └── GeometryHistoryMetrics.cpp
├── tests/
│   ├── GeometryUndoRedoSystemTests.cpp    # Existing baseline
│   ├── GeometryHistoryPropertyTests.cpp
│   ├── GeometryTransactionTests.cpp
│   ├── GeometryMultiObjectHistoryTests.cpp
│   ├── GeometrySnapshotIntegrityTests.cpp
│   ├── GeometryDeltaTests.cpp
│   ├── GeometryHistoryStressTests.cpp
│   ├── GeometryHistoryRecoveryTests.cpp
│   └── GeometryHistoryIntegrationTests.cpp
├── benchmarks/
│   └── GeometryHistoryBenchmarks.cpp
└── docs/
    ├── GEOMETRY_UNDO_REDO.md              # Existing contract
    ├── ARCHITECTURE_AND_ROADMAP.md        # This document
    ├── API_CONTRACT.md
    ├── INTEGRATION_GUIDE.md
    ├── PERFORMANCE_BUDGETS.md
    └── FAILURE_AND_RECOVERY.md
```

Do not create empty files or speculative stubs merely to match this tree. A file belongs here only when it owns real behavior or a useful, maintained contract.

---

## 5. Command and transaction model

### 5.1 Reversible operation contract

A geometry edit should be represented as an explicit operation with:
- A stable operation identifier.
- A human-readable action label.
- An operation category.
- Target object/mesh identifiers.
- Preconditions and validation result.
- An execute path.
- A reverse path or reversible state record.
- A postcondition check.
- A declared history cost and serialization policy.

Prefer immutable committed history entries. Do not allow editor UI code to mutate committed history records.

The system must not store raw pointers to short-lived editor widgets or transient tool instances in persistent history.

### 5.2 Transaction lifecycle

The required lifecycle is:

1. Resolve the target mesh/object and acquire the edit ownership required by the concurrency policy.
2. Capture the required pre-edit state.
3. Validate operation preconditions.
4. Execute the operation in an isolated or rollback-capable working state.
5. Validate geometry and topology postconditions.
6. Capture or derive the after-state/delta.
7. Commit the history entry atomically.
8. Publish the committed change to observers and refresh derived editor state.

If any step before commit fails, restore the pre-edit state and report a structured failure. A failed edit must not leave a half-applied mesh or a misleading history entry.

Undo and Redo must also be atomic: validate the destination state before publishing it as active. If restoration fails, the current live state and history cursor must remain consistent.

### 5.3 Grouped actions

A single user intention should normally create one history step:
- One sculpt brush stroke.
- One completed gizmo drag.
- One extrude operation, including its generated vertices/faces and required selection update.
- One topology repair operation.
- One multi-object transform.
- One command-editor operation that performs several geometry changes.

Use explicit begin/end boundaries. Do not create one history entry for every mouse-move event during a drag or every sample in a brush stroke.

Nested groups should have clearly defined semantics. Either support safe nesting or reject it explicitly; never silently produce ambiguous cursor behavior.

### 5.4 Multi-object atomicity

A transaction may contain multiple targets. It must record all required before/after states and commit as one logical unit.

If one target fails validation or cannot be restored, the transaction must not leave other targets committed independently. Cross-scene object creation/deletion remains coordinated by Level 3 rather than being reimplemented here.

---

## 6. Snapshot and delta strategy

### 6.1 Hybrid history

Do not replace full snapshots with deltas indiscriminately. Use a hybrid model:

- **Full snapshot:** reliable checkpoint, complex topology changes, recovery anchor, or operation where a delta is more expensive.
- **Delta:** sparse vertex/attribute changes, small selection changes, and localized edits with stable addressing.
- **Checkpoint:** periodic full state used to bound replay length and accelerate recovery.
- **Grouped delta:** a brush stroke or continuous gesture recorded as one reversible unit.

Each record must declare its representation and version. The restore path must not depend on the current UI tool still existing.

### 6.2 Stable identity and topology changes

Index-only addressing is fragile after vertex/edge/face insertion, deletion, remeshing, or reordering.

The geometry model should provide stable element IDs where feasible, plus explicit remapping tables for topology-changing operations. If stable identity cannot be preserved, the operation must record enough structural state to reverse safely.

Do not assume a vertex index refers to the same logical vertex after an arbitrary topology operation.

### 6.3 Memory budgeting and eviction

History must support both:
- Maximum entry count.
- Maximum retained byte budget.

Expose estimated and measured retained memory where practical. Eviction must preserve a valid undo boundary and never leave a delta whose required base checkpoint has been deleted.

When the budget is exceeded, prefer safe checkpoint-aware eviction. If a single operation exceeds the configured budget, apply a documented policy (reject history recording, use a full snapshot fallback, or mark the operation non-undoable only when the product explicitly permits it). Never silently claim an operation is undoable when it is not.

Compression is optional and must be benchmarked. Correctness and bounded memory take precedence over sophisticated compression.

---

## 7. State coverage contract

The history system must explicitly define which state each operation owns.

### Geometry state
- Vertex positions and all authoritative vertex attributes.
- Edges, faces, loops/corners, indices, and topology connectivity.
- Normals, tangents, and derived data according to the canonical mesh ownership contract.
- UV coordinates, vertex colors, custom attributes, and other editable channels.
- Submesh/material-slot assignments when they are part of the edited mesh state.
- Morph targets or deformation data when an operation changes them.
- Relevant mesh metadata and identifiers.

### Editor context state
- Vertex/edge/face/object selection.
- Selection mode and active component.
- Active object and relevant edit target.
- Pivot, transform orientation, and tool context only when the operation changes or depends on them.
- Relevant editor state needed to make Undo/Redo behavior understandable and deterministic.

Do not indiscriminately copy unrelated UI state into every geometry snapshot. Define ownership and capture policy per state domain.

### Derived data
Bounds, acceleration structures, GPU buffers, render caches, and other derived resources should normally be invalidated/rebuilt from authoritative geometry rather than copied blindly. Restoration must notify the owning systems to refresh their caches safely.

---

## 8. Integration contracts

### 8.1 Mesh Editing

Every supported destructive or state-changing mesh operation must use the shared transaction/history contract. Tool code must not directly mutate a mesh and then attempt to reconstruct history afterward.

### 8.2 Sculpting

A brush gesture should be one logical transaction. Record the affected region efficiently, preserve necessary attributes, and support cancellation before commit. Brush preview/intermediate samples must not flood the permanent history.

### 8.3 Topology operators

Extrude, inset, bevel, bridge, dissolve, merge, split, triangulate, remesh, repair, and similar operators must either:
- Produce a valid reversible operation record, or
- Use a full before/after snapshot where that is safer.

Topology validation and element-reference remapping are mandatory for structural edits.

### 8.4 Transform tools

Move, rotate, scale, pivot changes, and multi-selection transforms must create one entry per completed user gesture, not per frame or mouse event.

### 8.5 Selection

Selection-only changes should have an explicit policy. If selection is user-visible and expected to be restored by Undo/Redo, record it consistently. Avoid accidental history noise from hover, transient preview, or non-committed selection feedback.

### 8.6 Editor and command integrations

The UI should call a stable public API and display the operation label, target, and availability of Undo/Redo. Keyboard shortcuts and menu buttons must call the same history controller; they must not maintain separate cursors.

Natural-language commands and automation must use the same transaction entry point as manual tools. No privileged bypass path should mutate geometry outside the history contract unless explicitly marked as a non-user-visible internal maintenance operation.

### 8.7 Level 3 scene boundary

GeometryUndoRedo may receive stable target references and coordinate with Level 3 scene transactions through public contracts. It must not own scene hierarchy history, world loading, scene persistence, or duplicate scene-level Undo/Redo.

Dependency direction remains one-way: Level 4 may consume Level 3 public APIs; Level 3 must not depend on Level 4.

---

## 9. Public API evolution

Keep `UndoRedoStack` source compatibility during the transition where feasible. Add higher-level APIs alongside it, then migrate consumers deliberately.

A future API may conceptually provide:

- `BeginTransaction(description, targets, options)`
- `Execute(operation)`
- `CommitTransaction()`
- `RollbackTransaction()`
- `Undo()` and `Redo()`
- `CanUndo()` and `CanRedo()`
- `GetHistory()`
- `GetMetrics())
- `SetHistoryPolicy(policy))
- `ClearHistory(scope))

These names are design examples, not existing functions. Final signatures must match GPlatform naming, error/result, ownership, and dependency conventions.

Prefer explicit result types over ambiguous booleans for operations that can fail for multiple reasons. Define cancellation, validation, stale-target, memory-budget, and storage errors.

---

## 10. Persistence, recovery, and compatibility

Persistent history is a later-stage capability, not a prerequisite for the first correctness milestone.

If implemented:
- Use a versioned schema with explicit format version.
- Store stable target and element identifiers, never raw memory addresses.
- Validate all sizes, counts, indices, references, and payload boundaries before allocation or application.
- Use atomic writes and checksums or equivalent integrity verification.
- Bound decompression and allocation to prevent resource exhaustion.
- Handle missing assets and changed mesh versions explicitly.
- Reject incompatible history safely rather than applying corrupted or stale records.
- Keep history storage separate from the canonical project/scene save format unless a deliberate shared contract is approved.
- Provide recovery checkpoints and a clear policy for incomplete writes.

History persistence must not compromise the normal project save pipeline.

---

## 11. Concurrency, lifecycle, and safety

The initial production policy should be simple and explicit: one authoritative writer per geometry target, with background work operating on immutable snapshots or isolated working copies.

Requirements:
- No concurrent mutation of a live mesh while Undo/Redo applies a state.
- Define cancellation behavior for background topology or sculpt jobs.
- Detect stale target revisions before committing.
- Do not hold editor locks while doing expensive unrelated work.
- Keep GPU resources out of serialized history payloads.
- Notify rendering/viewport consumers after successful state publication.
- Ensure shutdown and object destruction release retained snapshots and history storage.
- Avoid dangling references when a target is deleted or replaced by Level 3.

A target deletion or replacement must invalidate or reconcile associated geometry history through an explicit lifecycle contract.

---

## 12. Validation and test strategy

A professional release requires more than a handful of example-based tests.

### P0 — Correctness tests
- Undo and Redo restore every authoritative geometry field.
- Failed operation leaves live state and cursor unchanged.
- Failed Undo/Redo leaves state and cursor unchanged.
- Commit after Undo invalidates the redo suffix.
- Capacity eviction preserves valid history boundaries. The current implementation has an entry-count limit only; byte-budget enforcement remains a documented gap.
- Empty/no-op transaction behavior is deterministic.
- Multi-object commit and rollback are atomic.
- Deleted or stale targets are handled safely.
- Invalid topology and malformed deltas are rejected without partial mutation.
- Exceptions and allocation failures do not corrupt the history cursor.

### P1 — Property and integration tests
- Randomized sequences of operations, Undo, Redo, and branching commits.
- Round-trip property: execute → undo → redo returns to the same canonical state.
- Delta application and reverse application match full snapshot results.
- Sculpt stroke and gizmo gesture produce one intended history unit.
- Topology operators preserve valid remapping and selection.
- Every supported editing tool is proven to use the shared history API.
- History and scene-level operations respect their ownership boundary.

### P2 — Scale, persistence, and recovery tests
- Large meshes with high vertex/face counts.
- Long operation sequences under a fixed memory budget.
- Repeated undo/redo stress.
- Save/reload history compatibility across schema versions.
- Truncated, corrupt, and incompatible history files.
- Cancellation and shutdown while background work is pending.
- Multi-object workloads and high-frequency editing.

### Benchmarks and observability

Measure:
- Capture and commit latency.
- Undo and Redo latency.
- Retained history bytes and peak temporary memory.
- Delta-to-snapshot size ratio.
- Checkpoint replay length.
- Validation cost.
- Allocation count and eviction frequency.

Do not set arbitrary performance claims. Establish representative benchmark scenes, record a baseline, and define budgets from measured editor responsiveness and supported hardware.

---

## 13. Build, packaging, and dependency policy

The current module is a standalone static library with the public alias `GPlatform::GeometryUndoRedo`, linked to `GPlatform::PrimitiveFactory`.

Preserve:
- The existing public include path where possible.
- The standalone target and alias.
- Installation/export behavior.
- Existing consumers and CMake integration.
- Test registration under `GPLATFORM_BUILD_TESTS`.

Future dependencies must be justified and minimal. The core history engine must not depend on editor UI, viewport, rendering backends, or platform-specific graphics resources.

Any new source/test/benchmark target must be added to this module's CMake configuration and verified with the supported compiler. Do not claim a build or test passed unless it was actually run.

---

## 14. Implementation roadmap

### Phase 0 — Contract and integration audit (P0)
- Map every geometry mutation entry point in MeshEditing, topology operators, sculpting, transform tools, and command integrations.
- Identify the canonical mesh state model and all authoritative fields.
- Define the Level 3 scene-history boundary.
- Create an integration matrix with owner, API call site, and test for each tool.
- Record baseline correctness and performance.

**Exit criteria:** no ambiguous state ownership; every current mutation path is classified as integrated, not integrated, or intentionally excluded.

### Phase 1 — Transactional correctness (P0)
- Introduce explicit transaction/result contracts.
- Add atomic commit and rollback.
- Add state and topology validation.
- Add stale-target/revision detection.
- Add multi-object transaction support.
- Preserve the existing stack API during migration.

**Exit criteria:** failure cannot leave partial geometry or inconsistent history; integration tests prove this.

### Phase 2 — Tool integration (P0/P1)
- Connect mesh editing operations.
- Connect topology operations.
- Connect transform gestures.
- Connect sculpt stroke lifecycle.
- Connect selection/context restoration where required.
- Route editor shortcuts and command automation through the same history controller.

**Exit criteria:** every supported user-facing geometry edit has an explicit, tested history policy.

### Phase 3 — Professional history UX (P1)
- Add named actions and operation metadata.
- Add grouped transactions.
- Add read-only history inspection.
- Add consistent keyboard/menu integration.
- Add configurable entry and memory budgets.

**Exit criteria:** history is understandable, predictable, and controllable from the editor.

### Phase 4 — Large-mesh performance (P1/P2)
- Introduce delta records for suitable operations.
- Add checkpoints and safe checkpoint-aware eviction.
- Add metrics and benchmarks.
- Optimize allocation and snapshot retention based on measurements.

**Exit criteria:** memory and latency meet documented budgets on representative large meshes without correctness regressions.

### Phase 5 — Persistence and recovery (P2)
- Add versioned history serialization if product requirements justify it.
- Add checksums, atomic writes, compatibility validation, and recovery tests.
- Define behavior when assets or target revisions have changed.

**Exit criteria:** incompatible or corrupted history is rejected safely; valid history can be restored reproducibly.

### Phase 6 — Advanced history (P3)
- Evaluate multi-branch history, user bookmarks, history merging, and collaborative editing only after linear transactional history is stable.
- Define conflict resolution and ownership before supporting concurrent users or shared edits.

**Exit criteria:** each advanced feature has a concrete use case, deterministic semantics, and dedicated tests.

---

## 15. Definition of Done

GeometryUndoRedo is not production-ready merely because Undo and Redo return true.

A release is eligible for production only when:
- The canonical state and ownership boundaries are documented.
- All supported operations use the shared transaction contract.
- Undo/Redo and rollback are atomic.
- Multi-object edits behave consistently.
- Topology and element references remain valid.
- Memory use is bounded by policy, not only entry count.
- Editor context restoration is explicitly specified.
- Integration, property, stress, and failure tests pass.
- Performance is measured on representative assets.
- Public API and serialization compatibility are documented.
- No duplicate geometry history implementation exists elsewhere.
- Build/test status is reported accurately.

---

## 16. Explicit non-goals and safeguards

- Do not duplicate Level 3 scene history.
- Do not put UI widget pointers into history entries.
- Do not serialize GPU handles or transient renderer state.
- Do not use index-only element references across arbitrary topology changes.
- Do not record every pointer/mouse movement as a permanent operation.
- Do not claim all tools are integrated without call-site evidence and integration tests.
- Do not create empty placeholder headers or fake implementations.
- Do not sacrifice correctness for compression or speculative advanced features.
- Do not silently discard a user's edit because a history budget was exceeded.
- Do not introduce circular dependencies between levels.

---

## 17. Ownership and repository rules

This directory remains the sole authoritative home for geometry Undo/Redo implementation, public contracts, tests, and documentation.

- Level 4 may depend on Levels 1–3 and documented acyclic Level 4 modules.
- Lower levels must never depend on Level 4.
- Mesh Editing and other clients consume this module's public API; they do not create competing geometry-history engines.
- Scene history remains owned by Level 3.
- Preserve existing integration and public include compatibility during migration.
- All GPlatform changes are made directly on `main`; do not create or switch to another branch.
- Never trigger, rerun, or dispatch GitHub Actions/workflows. The repository owner starts workflows manually.
- Report source changes, commits, builds, tests, and runtime validation separately and truthfully.

---

## 18. Reference files and next audit targets

Existing files inspected:
- `README.md`
- `CMakeLists.txt`
- `include/GPlatform/Modeling/Geometry/UndoRedoStack.hpp`
- `src/UndoRedoStack.cpp`
- `tests/GeometryUndoRedoSystemTests.cpp`
- `docs/GEOMETRY_UNDO_REDO.md`
- Root `CMakeLists.txt`

Next files and systems to inspect before implementation:
- Canonical Mesh definition owned by PrimitiveFactory.
- MeshEditing public operations and mutation call sites.
- MeshOperations and topology-changing operators.
- Level 3 scene history/transaction interfaces.
- Selection and editor-context ownership.
- Sculpting and transform gesture lifecycle.
- Geometry serialization and asset-version contracts.
- Existing diagnostics, event, and dependency-injection conventions.

This document is a target architecture and implementation plan. It does not assert that the proposed classes, files, integrations, persistence, or performance features already exist.
