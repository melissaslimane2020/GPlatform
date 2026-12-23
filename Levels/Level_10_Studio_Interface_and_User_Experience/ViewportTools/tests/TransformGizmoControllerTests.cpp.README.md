# TransformGizmoControllerTests.cpp — Test Architecture and Acceptance Contract

> **Document type:** normative test specification for the production-quality behavior expected from `TransformGizmoControllerTests.cpp`.
>
> This document describes what the test suite **must prove** when the controller and its dependencies reach the corresponding implementation stage. It is not an inventory of currently implemented tests and does not claim that every scenario below is already implemented, registered, executed, or passing.

## 1. Purpose

`TransformGizmoControllerTests.cpp` is the executable behavioral contract for the Level 10 viewport transform-gesture coordinator. It must prove that a user gesture can be started, previewed, committed as one reversible scene edit, cancelled safely, and rejected without corrupting the scene or its history.

The suite must test observable behavior through the public `GPlatform::Studio::ViewportTools::TransformGizmoController` API and the real owning systems:

- Level 3 `Scene::World` owns entity identity, world identity, generations, component storage, and hierarchy.
- Level 3 `Transform::TransformSystem` owns local/world transform access and mutation.
- Level 10 `Scene::SceneChangeHistory` owns reversible edit history.
- Level 10 `TransformGizmoController` owns the transient gesture state, axis constraints, before/preview snapshots, and hand-off to the preview sink.
- The viewport host owns pointer/ray conversion, hit testing, camera interaction, input capture, and visual overlay rendering.
- The renderer consumes scene and preview state for display; it is not a mutation path for this controller.

The tests must preserve those ownership boundaries. They must not make the controller responsible for renderer APIs, window messages, mesh topology, camera projection, or persistent user preferences.

## 2. Architectural invariants under test

Every test group must reinforce the following invariants.

### 2.1 One authoritative scene state

A drag preview is transient. Calling `Begin` or `Update` must not mutate the live `Scene::World` transform. Only an accepted `Commit` may write the final value, and that write must pass through `TransformSystem::SetLocal` using a still-valid entity handle and an existing transform component.

The preview sink is a presentation boundary. It receives a value snapshot (or a null clear request), not permission to mutate the scene.

### 2.2 One history transaction per gesture

A gesture that changes the transform and is committed successfully must create exactly one logical history entry. It must not create one entry per pointer update or per preview frame.

Undo must restore the captured before-value in the live world. Redo must restore the committed after-value in the live world. A failed, rejected, cancelled, or no-op gesture must not create a false history entry.

### 2.3 Identity and lifetime safety

Every state-changing boundary must reject stale entity handles, destroyed entities, handles from a different world, and targets whose transform component has been removed. A stale history command must not recreate a missing component as a side effect of `TransformSystem::Ensure`.

History callbacks must not dereference a destroyed world, transform system, document, or editing context. The lifetime of the history and its writer context must be bounded by the owning editing context. Tests must verify the chosen lifetime contract; a raw pointer captured by a callback is not, by itself, a lifetime guarantee.

### 2.4 Deterministic gesture semantics

`Update` deltas are cumulative from the snapshot captured by `Begin`, not incremental deltas to be accumulated from the preceding frame. Repeating the same valid delta from the same begin snapshot must produce the same preview.

Only the selected axes/components may change. Unselected components must remain bit-for-bit or contractually equivalent to the captured values, subject to the documented numerical representation policy.

### 2.5 Explicit coordinate-space contract

The current public API describes translation in parent-local units and rotation as additive Euler radians matching `TransformComponent`. Axis constraints are therefore interpreted in the target's parent-local component space by the current contract.

The host is responsible for converting viewport interaction into the delta contract. Tests must not silently treat a screen-space pixel delta as a world-space translation. If Local/World/View modes, pivots, snapping, or multi-selection are introduced later, they require explicit API contracts and separate test cases; they must not be inferred from the current three-mode API.

## 3. Public surface and dependencies

The primary subject is:

```cpp
#include "GPlatform/Studio/ViewportTools/TransformGizmoController.hpp"
```

The public contract currently exposes:

- `TransformGizmoMode`: `Translate`, `Rotate`, `Scale`.
- `TransformGizmoAxis`: `X`, `Y`, `Z`, `XY`, `XZ`, `YZ`, `XYZ`.
- `TransformGizmoDelta`: translation, rotation-radians, and multiplicative scale-factor arrays.
- `PreviewSink`: callback receiving an `EntityHandle` and either a pointer to a preview value or null to clear it.
- `Begin`, `Update`, `Commit`, `Cancel`, `IsActive`, `Target`, and `PreviewTransform`.

The fixture must construct the real collaboration graph in a valid lifetime order:

1. `Scene::World`.
2. Entities and their required `TransformComponent` values.
3. `TransformSystem` bound to that world.
4. `SceneChangeHistory` bound to the same editing context.
5. The controller, with a controlled preview sink.

The world, transform system, and history must outlive the controller and every history callback that references them. Tests must not create dangling references deliberately except in a dedicated lifetime harness that proves safe invalidation without invoking undefined behavior.

## 4. Test fixture design

A reusable fixture should provide:

- One world and a deterministic set of entities.
- A target with non-trivial position, rotation, and non-uniform scale values, so accidental resets are visible.
- Optional parent/child entities for hierarchy-sensitive tests.
- A transform system and a bounded history.
- A preview sink spy recording calls, target handles, accepted/rejected results, copied values, clear requests, and controlled exceptions.
- Helpers for approximate float comparisons with a documented absolute/relative tolerance.
- Helpers to snapshot the live component, history counts, active state, target handle, and preview state before an operation.

The sink spy must copy the pointed-to preview value during the callback. It must never retain the raw pointer passed by the controller after the callback returns.

Tests should use explicit failure reporting rather than relying exclusively on `assert` if the test configuration can compile assertions out. The active test target must guarantee that its checks remain enabled in every supported build configuration.

Fixture cleanup must be deterministic. Any active gesture should be cancelled or otherwise ended before its world/context is destroyed. Tests must not hide lifecycle defects by leaking fixture objects.

## 5. Required test groups

The test suite should be organized into clearly named cases or helper groups. A single executable is acceptable for a small deterministic suite, but the source must remain readable and failure output must identify the violated contract. As the suite grows, split it into source files or CTest cases while keeping ownership under ViewportTools.

### 5.1 Construction and idle state

Prove that:

- A newly constructed controller is inactive.
- Its target is empty/invalid according to the public handle contract.
- Construction does not mutate the world or history.
- An absent preview sink is valid and does not prevent a gesture.
- Construction with a sink does not call the sink before a gesture starts.
- Destruction of an inactive controller has no observable scene/history side effect.

### 5.2 Begin validation

For each supported mode and axis/plane constraint, verify that a valid target with a transform component can begin.

Reject and preserve the idle state for:

- An empty/default handle.
- A handle from another `Scene::World`.
- A stale generation after entity destruction and ID reuse, if the world supports reuse.
- A destroyed entity.
- An entity without `TransformComponent`.
- An invalid mode enum value.
- An invalid axis enum value.
- A second `Begin` while a gesture is already active.

For every rejected begin, verify that the live world and history are unchanged and no false active state remains.

For an accepted begin, verify that:

- The full handle is retained as the gesture target.
- The before snapshot equals the target's local transform at begin time.
- The initial preview equals that same snapshot.
- The sink receives the correct target and preview value.
- The live world remains unchanged.
- History counts and undo/redo availability remain unchanged.

If the sink rejects the initial preview or throws, verify the documented failure state, including whether a compensating clear is required. The contract must specify this explicitly so the host cannot be left with an orphaned overlay.

### 5.3 Translation constraints

Test each constraint independently:

| Constraint | Components that may change |
|---|---|
| X | position[0] |
| Y | position[1] |
| Z | position[2] |
| XY | position[0], position[1] |
| XZ | position[0], position[2] |
| YZ | position[1], position[2] |
| XYZ | all position components |

For each case:

- Supply non-zero values on selected and unselected components.
- Verify selected components equal `before + cumulativeDelta`.
- Verify unselected components remain unchanged.
- Verify rotation and scale remain unchanged.
- Verify the live world remains unchanged until commit.
- Repeat the same delta and prove the result does not accumulate.
- Apply a second cumulative delta and prove it is calculated from the original begin snapshot, not the preceding preview.

Use a non-zero initial position on every axis. Zero-valued fixtures can conceal accidental component resets.

### 5.4 Rotation constraints

Verify all seven axis/plane constraints for rotation, using radians.

Prove that:

- Selected Euler components are calculated from the captured before-value plus the supplied delta.
- Unselected rotation components are preserved.
- Translation and scale are preserved.
- The documented angle convention is followed.
- Repeated identical cumulative updates are deterministic.
- Large but finite angles follow the declared normalization policy (or are preserved if normalization is not part of the contract).

Do not test quaternion semantics against an Euler-component API. If the implementation later changes representation, the public contract and reference expectations must change together.

### 5.5 Scale constraints and degeneracy

Verify multiplicative scale relative to the before snapshot, independently for X, Y, Z, XY, XZ, YZ, and XYZ.

Include:

- Uniform and non-uniform starting scale.
- Positive factors smaller than one.
- Positive factors greater than one.
- Factor equal to one (no scale change).
- Zero, negative, and near-zero factors at and around the declared threshold.
- Very large factors that overflow the resulting component.
- Very small factors that underflow or violate the declared minimum scale.
- Negative starting scale, if the owning transform contract permits it.

The suite must distinguish an invalid input from a finite but unsupported result. The minimum/maximum scale policy must be documented by the implementation and tested at exact boundary values. Do not let a test accidentally canonize a magic epsilon that is not part of the public contract.

For rejected scale updates, prove that the last accepted preview remains intact, the live world is unchanged, and the gesture can still be cancelled or handled according to the documented state machine.

### 5.6 Numerical input and result validation

Test NaN and positive/negative infinity in every delta array and every component position, including components not selected by the current axis and values unused by the current mode.

The API must state whether unused fields are required to be finite. The implementation and tests must agree; validation must not be accidental or mode-dependent without documentation.

Also test:

- Finite inputs whose addition/multiplication overflows.
- Finite inputs whose result becomes non-finite.
- Signed zero where relevant.
- Values near comparison tolerance.
- No-op values and repeated values.
- Large/small magnitudes supported by the transform domain.

A rejected update must not publish a partial transform. The preview must remain the last successfully accepted value, and the live world/history must remain unchanged.

### 5.7 Preview sink behavior

The preview sink is an external callback and must be treated as a failure boundary.

Verify:

- Accepted preview publication.
- Rejection of an update after a previous accepted preview.
- Initial preview rejection.
- Sink exception during begin, update, commit-clear, and cancel-clear paths where applicable.
- Null clear publication on successful commit.
- Null clear publication on cancellation.
- Correct target handle on every callback.
- No mutation of the live world by the controller's preview path.
- No dangling preview pointer assumptions.
- Repeated cancellation and cleanup behavior.
- The controller's active/idle state after each sink outcome.

The contract must explicitly decide whether failure to clear an overlay is a recoverable presentation failure, whether the controller becomes idle, and how the host can retry cleanup. A boolean return must not conceal an active gesture or stale overlay with no recovery route.

Callbacks must not be invoked while holding internal locks if synchronization is added later. Reentrancy behavior must be specified and tested before callbacks can call back into the controller.

### 5.8 Commit and history integration

For a changed, valid gesture:

- Commit returns `SceneChangeStatus::Applied`.
- The final preview value is written to the live component through `TransformSystem`.
- Exactly one history entry is added.
- The entry contains the intended operation description and target/property metadata.
- The controller becomes inactive after successful commit.
- The preview clear operation is issued.
- The live transform equals the committed preview.
- The before snapshot remains the value that Undo must restore.

For a no-op gesture:

- Commit returns `Empty`.
- No history entry is added.
- The live world remains unchanged.
- The preview is cleared and the controller becomes idle according to the contract.

For failed history application:

- Commit must not report success.
- The live scene must not be left partially modified.
- No history entry may falsely represent an unapplied edit.
- The controller's active state and preview must follow a documented retry/cancel policy.
- A later retry must not apply a different or stale target accidentally.

Test empty and non-empty descriptions. Verify that the default description is deterministic and meaningful.

### 5.9 Undo and redo against the real world

Do not test history only by checking `CanUndo()` or history counters. Read the component through `TransformSystem::GetLocal` after every operation.

Prove the complete sequence:

1. Begin.
2. One or more cumulative updates.
3. Commit.
4. Verify committed value.
5. Undo.
6. Verify exact before value.
7. Redo.
8. Verify exact committed value.

Also verify:

- A new committed edit after Undo invalidates the redo branch according to SceneChangeHistory.
- A cancelled gesture creates no undo step.
- A failed commit creates no false undo step.
- A no-op commit creates no undo step.
- Repeated Undo/Redo at history boundaries returns the documented status.
- The command remains bound to the original world/target identity.

### 5.10 Stale target and component removal

Exercise invalidation at every gesture boundary:

- Destroy the target after Begin but before Update.
- Destroy the target after Update but before Commit.
- Remove `TransformComponent` after Begin.
- Remove `TransformComponent` after Update.
- Replace/reuse an entity ID with a different generation where supported.
- Attempt Undo after the target component has been removed.
- Attempt Redo after the target has become invalid.

The controller and history writer must reject stale state. They must never silently recreate a missing component through `TransformSystem::Ensure`, mutate a replacement entity, or report a successful operation against an invalid target.

Verify that the preview is invalidated/cleared and that the state machine cannot continue using a stale snapshot.

### 5.11 Parent/child hierarchy and transform ownership

Because the current delta contract is parent-local, tests must verify that:

- A child gesture changes the child's local transform, not its parent's.
- Parent transform values remain unchanged.
- Sibling transforms remain unchanged.
- The controller does not rewrite world-space values into local fields.
- A parent change during a gesture is detected or handled by the documented conflict policy.
- The target's entity handle remains valid across supported hierarchy changes.
- World-transform observations after commit/undo/redo are consistent with the real TransformSystem hierarchy composition.

The TransformSystem suite owns the exhaustive matrix composition/cache algorithm tests. ViewportTools tests should verify the controller's integration with that contract, not duplicate every TransformSystem unit test.

### 5.12 Cancel and recovery

Verify that cancellation:

- Is rejected when no gesture is active, if that is the documented API behavior.
- Clears the preview using a null sink value.
- Does not mutate the live transform.
- Does not add, remove, or reorder history entries.
- Returns the controller to idle.
- Is safe when called repeatedly.
- Remains safe after a rejected update.
- Remains safe after target destruction or component removal.
- Handles sink rejection and exceptions according to the explicit cleanup policy.

After cancellation, a fresh Begin on a valid target must work and must capture a fresh before snapshot rather than reusing the cancelled gesture's state.

### 5.13 State-machine and sequence tests

Test legal and illegal operation sequences, including:

- Update before Begin.
- Commit before Begin.
- Cancel before Begin.
- Begin twice.
- Update after successful Commit.
- Update after Cancel.
- Commit after Cancel.
- Cancel after Commit.
- Multiple Update calls followed by one Commit.
- Failed Update followed by a valid Update.
- Failed Commit followed by retry or Cancel, as specified.

A compact model-based test can generate operation sequences and compare the controller against a small reference state machine. Keep the model independent of controller implementation details.

### 5.14 History capacity and branch behavior

Use a deliberately small `SceneChangeHistory` capacity to verify that controller commits obey the history's bounded semantics:

- One gesture consumes one history slot.
- No-op and cancelled gestures consume none.
- Capacity eviction does not corrupt the current world value.
- Undo/Redo branch behavior remains consistent after a new edit.
- Controller behavior does not depend on the default history capacity.

### 5.15 Stress and repeatability

The deterministic unit executable should include a bounded repeat loop covering many Begin/Update/Commit and Begin/Update/Cancel cycles. Verify after each iteration:

- The controller returns to idle.
- No preview remains visible.
- The world equals the expected value.
- History counts match the number of successful changed commits.
- No-op/cancelled/failed gestures do not inflate history.
- No state leaks from one gesture into the next.

Long-running stress, allocation tracking, sanitizers, and performance benchmarks should be separate opt-in suites where appropriate. Do not turn hardware-, renderer-, or wall-clock-sensitive checks into flaky unit tests.

## 6. State transition contract

The test suite should validate an explicit state machine equivalent to the following. Exact internal state names are implementation details; externally observable behavior is the contract.

| Current state | Operation | Required outcome |
|---|---|---|
| Idle | Begin valid target | Active with captured before/preview |
| Idle | Update / Commit / Cancel | Rejected or documented Empty/Invalid result |
| Active | Update valid delta | Preview replaced atomically |
| Active | Update invalid delta | Last accepted preview preserved |
| Active | Commit changed value | One history transaction; then idle on success |
| Active | Commit unchanged value | No history transaction; then idle |
| Active | Commit failure | No false success; explicit retry/cancel policy |
| Active | Cancel | No scene/history mutation; preview cleanup |
| Active | Target invalidated | Gesture invalidated; no stale write |
| Idle after end | Begin again | Fresh snapshot and clean state |

Every row must have an executable test. If an outcome cannot be asserted because the API exposes insufficient state, improve the API or add a narrowly scoped observable result rather than testing private implementation fields.

## 7. Test organization and naming

Recommended logical grouping inside the test source:

- `ConstructionAndBeginTests`
- `TranslationConstraintTests`
- `RotationConstraintTests`
- `ScaleConstraintTests`
- `NumericalValidationTests`
- `PreviewSinkTests`
- `CommitHistoryTests`
- `UndoRedoIntegrationTests`
- `StaleTargetTests`
- `HierarchyIntegrationTests`
- `CancelAndRecoveryTests`
- `GestureStateMachineTests`
- `BoundedHistoryTests`
- `RepeatedGestureTests`

These names describe test responsibilities, not a requirement to create one class per group. Keep test helpers local to the suite unless they are genuinely shared test support. Do not add production-only test hooks or expose private controller internals solely to make assertions easier.

## 8. Build and CTest integration

The owning module is:

`Levels/Level_10_Studio_Interface_and_User_Experience/ViewportTools/`

The owning CMake target is `GPlatform::ViewportTools`. The test executable must link that target and exercise the actual compiled implementation. It must not compile a copied version of `TransformGizmoController.cpp` or a duplicate TransformSystem implementation.

The existing module CMake registration currently follows this pattern:

```cmake
if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformViewportToolsTests
        tests/TransformGizmoControllerTests.cpp
    )
    target_link_libraries(GPlatformViewportToolsTests
        PRIVATE GPlatform::ViewportTools
    )
    add_test(
        NAME GPlatform.ViewportTools.TransformGizmoController
        COMMAND GPlatformViewportToolsTests
    )
endif()
```

The repository root includes the ViewportTools module and gates its test executable through `GPLATFORM_BUILD_TESTS`. Preserve that ownership and option behavior. Any future split into multiple executables must retain unique CTest names and link the owner target.

The test target must use the repository's active C++ standard, warning policy, and assertion/check policy. If checks rely on `assert`, the build must guarantee assertions are enabled in every configuration used for verification; otherwise use an always-active test assertion mechanism.

Suggested focused invocation after a supported local configure/build:

```powershell
cmake --preset <repository-supported-test-preset>
cmake --build <configured-build-directory> --target GPlatformViewportToolsTests
ctest --test-dir <configured-build-directory> --output-on-failure -R "^GPlatform\\.ViewportTools\\.TransformGizmoController$"
```

The preset and build-directory placeholders must be replaced with values that actually exist in the current repository/environment. Do not invent a preset or claim these commands passed without executing them.

## 9. Test ownership and dependency boundaries

Per `Levels/TEST_OWNERSHIP.md`, active tests belong beside the system whose behavior they verify and link the owning exported target. The ViewportTools controller's own gesture behavior belongs here.

Use the owning subsystem's tests for deeper contracts:

- TransformSystem unit tests own matrix composition, cache invalidation, hierarchy propagation, and local/world transform correctness.
- SceneChangeHistory tests own bounded history mechanics, batching, rollback, saved-state tracking, and generic Undo/Redo behavior.
- ECSWorld tests own entity handles, generation, component lifecycle, and world identity.
- Renderer/Viewport host integration tests own drawing, hit testing, camera interaction, device input, and overlay resource lifecycle.

ViewportTools integration tests must still prove that these real contracts are connected correctly through the controller. They must not duplicate or bypass the owning system's implementation.

## 10. What must not be tested here

Do not make this suite:

- A renderer pixel/golden-image test.
- A Direct3D device or swap-chain test.
- A Win32 message-pump or mouse-driver test.
- A camera projection/ray-casting algorithm suite.
- A mesh topology or vertex-editing suite.
- A duplicate TransformSystem matrix-math suite.
- A generic SceneChangeHistory implementation suite.
- A benchmark disguised as a correctness test.
- A test that mutates the live world directly to simulate a successful preview.
- A test that treats a callback invocation as proof that the viewport visibly rendered the overlay.
- A test that passes merely because a history counter changed without verifying the real scene component.

Those concerns belong to their owning modules or to explicit integration tests at the viewport-host boundary.

## 11. Failure diagnostics

A failing test should identify:

- The gesture phase (`Begin`, `Update`, `Commit`, `Cancel`, `Undo`, or `Redo`).
- The mode and axis/plane.
- The target identity/generation context where safe to report.
- The expected and actual transform component.
- Whether the live world, preview sink, or history changed unexpectedly.
- The expected controller state after failure.

Avoid logging raw memory addresses, private project data, or unbounded per-frame traces. Diagnostics should be deterministic and useful in CI logs.

## 12. Acceptance gates

The test suite is considered adequate for a production release only when all applicable gates below are satisfied by executed tests and reviewed implementation.

| Gate | Required evidence |
|---|---|
| Begin validation | All valid modes/axes accepted; invalid identity/state rejected |
| Preview isolation | No live-world mutation before commit |
| Axis constraints | All seven constraints verified for all three modes |
| Cumulative semantics | Repeated deltas do not accumulate accidentally |
| Numeric safety | Non-finite and invalid/overflow results rejected atomically |
| Preview boundary | Sink accept/reject/throw/clear paths verified |
| Commit | Exactly one real scene/history transaction per changed gesture |
| No-op | No false history entry |
| Undo/Redo | Actual component values restored and reapplied |
| Stale identity | No writes to deleted, replaced, or foreign-world targets |
| Component lifecycle | Missing components are not recreated by stale history commands |
| Hierarchy | Parent-local semantics and real TransformSystem integration verified |
| Cancel | Scene/history unchanged; transient preview cleaned up |
| Recovery | Every failure leaves a documented, recoverable state |
| Lifetime | No callback uses an expired editing context |
| Build registration | Test is compiled once, registered once, and linked to the owning target |
| Repeatability | Deterministic repeated runs; no hidden state leakage |
| Broader verification | Relevant integration/sanitizer/stress checks run where supported |

A test file existing, a CTest entry existing, or a successful compile is not evidence that these gates pass. Reports must state which test cases were implemented, which were executed, and which remain unverified.

## 13. Current implementation observations (baseline, not acceptance claims)

The repository version inspected for this document exposes a single `main()`-based test executable. It currently exercises a useful end-to-end path involving:

- X-axis translation and preview isolation.
- Commit through SceneChangeHistory.
- Undo rejection after component removal, followed by successful Undo/Redo after restoring the component.
- Y-axis Euler rotation.
- Scale cancellation and rejection of a zero scale factor.
- Rejection of a stale handle after entity destruction.

The current source does not, by itself, demonstrate the full matrix of seven axis/plane constraints across all modes, all numeric boundary cases, preview sink rejection/exception behavior, every state-machine sequence, external edit conflicts, full lifetime invalidation, or stress/concurrency guarantees. Those are requirements for future coverage, not claims about current test results.

The controller implementation currently keeps a failed `Commit` active when the history operation does not return `Applied`, while a successful commit and a no-op commit reset the gesture. Tests should pin this behavior only after the intended retry/cancel contract is explicitly accepted and documented. Likewise, the sink's boolean result and exception handling require explicit cleanup semantics for rejected preview and clear callbacks.

The current test target is registered as `GPlatform.ViewportTools.TransformGizmoController` under `GPLATFORM_BUILD_TESTS`. This document does not assert that the target has been built or run in any environment.

## 14. Change-control rule

Whenever the controller's public contract changes, update this document and the executable tests in the same change. In particular, changes to coordinate space, pivot semantics, axis interpretation, scale policy, preview failure handling, commit retry behavior, multi-selection, concurrency, or editing-context lifetime require:

1. An explicit API/architecture decision.
2. Updated positive and negative test cases.
3. Updated CTest/build registration if the suite is split.
4. Updated module documentation where the user-visible contract changes.
5. Evidence-based reporting of commands actually run and their results.

Do not weaken or delete a failing test merely to make the suite green. Resolve the underlying contract or implementation defect and preserve a regression case.

## 15. Governing principle

**The controller test suite must prove that a viewport gesture is a safe, deterministic, reversible scene transaction.** It must demonstrate that preview is not committed state, that the owning transform and history systems remain authoritative, and that invalid input, stale identity, callback failure, cancellation, or lifecycle changes cannot silently corrupt the scene.

That is the standard for `TransformGizmoControllerTests.cpp`; the number of assertions or the apparent success of a simple drag is not a substitute for that proof.
