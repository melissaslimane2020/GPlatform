# TransformGizmoController — Engineering Contract

## 1. Purpose

`TransformGizmoController.hpp` defines the editor-facing transaction boundary for manipulating a scene entity through a viewport transform gizmo. Its responsibility is to turn a validated user gesture into one deterministic, reversible scene edit while keeping interaction, preview presentation, scene ownership, transform evaluation, and rendering independently owned.

This document specifies the intended complete contract. It is a design target and behavioral specification, not a claim that every capability described here is already implemented.

The controller is not a renderer, camera, input-device abstraction, mesh editor, scene serializer, or general-purpose transform system. It coordinates those systems through narrow contracts and must not duplicate their responsibilities.

## 2. Architectural ownership

| Concern | Owner | Controller relationship |
|---|---|---|
| Entity identity, generation, world membership, components, hierarchy | Level 3 `Scene::World` / ECSWorld | Validate handles; never own entity storage |
| Local and world transform semantics, hierarchy evaluation and cache invalidation | Level 3 `TransformSystem` | Read and request validated writes through its public contract |
| Reversible edit commands, undo/redo cursor, saved-state tracking | Level 10 `SceneChangeHistory` | Submit one atomic command per completed gesture |
| Pointer, keyboard, mouse, pen, touch, snapping preferences and hit testing | Viewport host / input layer | Receive normalized gesture intent; do not inspect device APIs |
| Gizmo drawing, overlays, selection visualization and camera projection | Viewport presentation / Renderer | Publish preview data; never use rendering as a scene mutation route |
| Mesh topology, vertex editing and mesh-specific undo | Level 4 geometry tools | Remain separate; object transform edits do not rewrite mesh vertices |
| Project, scene and asset persistence | Owning scene/project persistence systems | No direct file I/O |

The dependency direction is deliberate: the controller depends on scene and transform contracts and exposes presentation-neutral preview data. Renderer and input code must not become hidden dependencies of the controller.

## 3. Core invariants

A conforming implementation must preserve all of the following:

1. **Identity safety.** Every gesture is bound to the complete `Scene::EntityHandle`, including world identity and generation. An entity ID alone is never sufficient for delayed work or history callbacks.
2. **Single source of truth.** `Scene::World` owns component data. `TransformSystem` owns transform operations. The controller keeps only a gesture snapshot and preview value.
3. **Preview isolation.** Updating a drag never mutates the live scene component, emits a committed scene edit, or adds an undo entry.
4. **One gesture, one command.** A successful non-empty gesture creates exactly one history operation. Pointer-move frequency must not affect history size.
5. **Cancel is non-committing.** Cancel restores the presentation to the live scene and creates no history record.
6. **Determinism.** A given begin snapshot, mode, constraint, and cumulative gesture delta produce the same preview independent of frame rate or event frequency.
7. **Failure containment.** Invalid input, stale identity, rejected preview, failed scene write, or history rejection must not silently produce a partially committed edit.
8. **Explicit coordinate spaces.** Every input delta and constraint identifies its coordinate space; no implicit mixing of local, parent, world, view, and screen coordinates is allowed.
9. **Lifetime safety.** No retained command or callback may dereference a destroyed world, transform system, editing context, or controller.
10. **No renderer ownership leakage.** Preview presentation is transient and cannot become a second authoritative transform store.

## 4. Public API contract

The public header should remain a small, stable C++20 interface. It should expose the gesture concepts and the operations needed by a viewport host, while keeping implementation details, numerical helpers, adapters, and storage private.

### 4.1 Modes

The controller must support:

- **Translate:** move the entity origin along an axis or within a plane.
- **Rotate:** rotate around a selected axis or a well-defined free-rotation constraint.
- **Scale:** scale along an axis, in a plane, or uniformly.

Mode changes during an active gesture must be rejected or explicitly terminate the previous gesture; they must never reinterpret already accumulated input.

### 4.2 Constraints

Constraints must express both the constrained dimensions and their coordinate frame. The minimum useful set is:

- X, Y and Z axis constraints.
- XY, XZ and YZ plane constraints.
- XYZ / unconstrained three-dimensional operation where meaningful.
- Uniform scale.
- Explicit local, parent, world and view-oriented frames where supported by the viewport.

A plane constraint is not merely three independent booleans: it represents motion in a two-dimensional subspace. The host is responsible for mapping pointer rays to that subspace; the controller validates and applies the resulting normalized delta.

The selected constraint must be immutable for the duration of a gesture unless a documented interaction explicitly starts a new gesture.

### 4.3 Gesture lifecycle

The lifecycle is a strict state machine:

`Idle → Begun → Previewing → Committing → Idle`

and, on cancellation:

`Begun/Previewing → Cancelling → Idle`

- **Begin:** validate mode, constraint, target identity, required component, editing context and current transform; capture the immutable before-state; initialize the preview; establish the preview session.
- **Update:** validate the cumulative gesture input, derive a new candidate from the original before-state, apply constraints and numerical policy, and publish it as a transient preview.
- **Commit:** revalidate target and context, compare before/after using the documented transform equality policy, then submit one reversible command to history. Clear the preview only when the gesture has reached a terminal state.
- **Cancel:** discard the candidate, clear the matching preview session, release gesture resources and return to Idle.
- **Reset / invalidation:** safely terminate a gesture when its target, scene, editing context, or required component becomes invalid.

Illegal transitions must return an explicit status and leave the controller in a documented, recoverable state. A boolean alone is insufficient to diagnose all meaningful failures; the public API should provide a compact result/status model without exposing implementation exceptions.

## 5. Transform and numerical semantics

### 5.1 Snapshot-based cumulative updates

Gesture updates must be cumulative relative to the transform captured by Begin, not accumulated relative to the previous frame. This prevents frame-rate-dependent drift and makes repeated delivery of the same input idempotent.

For a local transform represented by position (p_0), orientation (q_0), and scale (s_0), the conceptual operations are:

- Translation: (p = p_0 + Delta p)
- Rotation: (q = operatorname{Normalize}(Delta q \, q_0)) or the explicitly documented frame-order equivalent
- Scale: (s = s_0 odot f), where (f) is a multiplicative factor vector and (odot) is component-wise multiplication

The actual composition order must match the TransformSystem's documented convention. Do not silently substitute a different convention in the gizmo layer.

### 5.2 Coordinate-space rules

- Local/parent-local edits must be expressed relative to the entity's parent transform.
- World-space edits must be converted through the parent world transform before writing local values.
- View-space manipulation must be resolved by the viewport host into a declared world or parent-space delta before it reaches the controller.
- A root entity and a child entity must obey the same documented API semantics.
- Non-uniform parent scale, rotated parents, and non-invertible parent transforms must be handled explicitly. If conversion is mathematically undefined or numerically unstable, reject the update rather than fabricate a result.

### 5.3 Rotation

The controller must use radians internally and document handedness, axis convention, composition order, and the coordinate frame in which a rotation delta is applied. It must avoid accidental Euler wrap discontinuities and gimbal-lock surprises.

If the scene's persisted `TransformComponent` remains Euler-based, conversion to and from that representation must be centralized and tested. A future quaternion-capable scene representation must not require the viewport host to change its input semantics.

### 5.4 Scale

Scale policy must be explicit:

- Reject zero, non-finite, and near-singular values according to a documented tolerance.
- Decide explicitly whether negative scale / mirroring is supported; never permit it accidentally through a sign change.
- Uniform scaling must preserve the intended proportionality.
- Repeated updates must always derive from the Begin snapshot.
- Overflow and underflow must be detected before preview publication or scene commit.

### 5.5 Numeric validation

Reject NaN and infinity in every supplied component, and reject any derived value that becomes non-finite. Use named tolerances with documented units and rationale. Define a stable no-op comparison policy so tiny floating-point noise does not create meaningless history entries, while intentional small edits are not discarded arbitrarily.

## 6. Preview contract

Preview is a presentation-only projection of the candidate transform.

A preview contract must define:

- A unique gesture/session token so stale callbacks cannot clear a newer preview.
- The full entity handle and candidate transform.
- Whether the preview is accepted, rejected, or unavailable.
- Clear/replace semantics and behavior when the viewport is closed or its target disappears.
- Thread-affinity and ownership of the preview payload.
- Whether the receiver copies the value synchronously or retains an immutable owned snapshot.

The preview receiver must never mutate `Scene::World`. The controller must not expose a pointer to mutable internal state whose lifetime ends on the next update. A rejected preview must not replace the last accepted candidate. Clearing a preview must be idempotent and scoped to the originating session.

When no preview receiver is installed, the API must define whether the gesture is still valid for non-visual/test use or must fail fast. This behavior must be consistent and documented.

## 7. Commit, Undo and Redo

A successful commit must submit one semantic scene command containing:

- Stable target identity and the owning scene/editing-context identity.
- The property being changed.
- The immutable before-state and after-state.
- A stable human-readable description suitable for history UI.
- A writer/adapter that revalidates the target and writes through the authoritative transform API.
- A well-defined failure result if the entity, component, context, or transform service is no longer valid.

The command must not capture raw pointers to short-lived objects unless their lifetime is guaranteed by an explicit owner token. Prefer a context-owned command adapter or lifetime-checked handle. The editing context must coordinate destruction and history clearing; the controller must not assume that a raw pointer remains valid merely because Begin succeeded.

Undo must restore the before-state to the real scene component. Redo must restore the after-state. Both must revalidate identity and component presence and must fail safely if the target has been destroyed, replaced, moved to another world, or had its transform component removed. Neither operation may silently recreate a missing component.

The history system owns command ordering, capacity, saved-state identity and redo-branch invalidation. The controller must not implement a parallel undo stack.

### Commit failure policy

The API must distinguish at least: no active gesture, invalid/stale target, invalid candidate, no effective change, preview rejection, history rejection, scene-write failure, and successful commit. On failure, it must specify whether the gesture remains active for retry or is cancelled. It must never report success before the authoritative scene write and history acceptance have both succeeded.

## 8. Concurrency, reentrancy and lifetime

The controller and its preview session should have a declared threading model. Unless all collaborators explicitly guarantee thread safety, gesture lifecycle methods and preview callbacks should be confined to the owning editor thread.

Callbacks are external code. The implementation must account for callbacks that throw, close the viewport, invalidate the target, re-enter the controller, or destroy the editing context. Do not invoke user callbacks while holding internal locks. If reentrancy is unsupported, detect it and return a defined error rather than corrupting state.

A controller must not outlive its world, transform service, history, or editing context. This should be enforced through an owning context, weak/lifetime token, or another explicit mechanism—not only a comment. A history command may outlive the controller, so its dependencies require their own safe lifetime strategy.

## 9. Error handling and observability

Failures must be actionable without coupling this header to a logging backend. Provide structured status values and optional diagnostic context suitable for the owning editor to log.

Useful diagnostics include gesture/session ID, target handle validity, mode, constraint, coordinate frame, rejection reason, and commit/history outcome. Do not log every pointer update by default; use counters or sampled diagnostics for high-frequency paths.

Exceptions from user-provided callbacks must not escape a `noexcept` boundary or leave the state machine half-transitioned. Avoid broad exception swallowing that hides programming errors without reporting a failure status.

## 10. Responsibilities deliberately outside this class

The following belong to the viewport host or other owning systems:

- Mouse, keyboard, pen and touch event acquisition.
- Camera projection, ray construction, gizmo hit testing and screen-space handle sizing.
- Snapping to grid, angle increments, surface alignment and pivot policy, unless passed as an explicit immutable gesture policy.
- Drawing axes, planes, rings, labels, hover states and selection outlines.
- Selection management and multi-selection policy.
- Asset loading, scene serialization and autosave.
- Mesh vertex/edge/face editing.
- Renderer resource allocation and GPU synchronization.

The host may provide normalized deltas and policy values, but it must not bypass the controller and write transforms directly for a gizmo gesture.

## 11. Required validation strategy

The module's tests should verify behavior through the public API and real `World`, `TransformSystem`, and `SceneChangeHistory` contracts. Tests must not pass merely because a mock preview object changed.

### Unit tests

- Valid and invalid modes, constraints, handles and lifecycle transitions.
- Axis and plane filtering for every mode.
- Snapshot-based cumulative update determinism.
- Translation, rotation and scaling semantics, including parent-space conversion.
- NaN, infinity, overflow, underflow, zero and near-zero scale rejection.
- No-op detection and tolerance boundaries.
- Preview acceptance, rejection, replacement and idempotent clearing.
- Callback exceptions and documented reentrancy behavior.

### Integration tests

- Preview does not mutate the live `TransformComponent`.
- Commit changes the authoritative component exactly once.
- Undo and Redo restore exact expected scene values.
- A failed commit does not create a history entry.
- A missing component is not recreated by Undo/Redo.
- Child entities under translated, rotated and non-uniformly scaled parents behave according to the coordinate-space contract.
- Multiple gizmo gestures integrate correctly with the existing scene history and saved-state tracking.

### Failure-recovery tests

- Entity destruction or generation change during a gesture.
- Scene/world replacement and editing-context shutdown.
- Viewport closure during preview.
- Preview receiver rejection or exception.
- History rejection and writer failure.
- Target component removal between commit and Undo/Redo.
- Repeated Cancel, repeated clear, and stale session callbacks.
- Callback reentrancy and collaborator lifetime invalidation.

### Concurrency and stress tests

If cross-thread calls are supported, test the declared synchronization model under concurrent invalidation and preview delivery. Otherwise test that off-thread calls are rejected deterministically.

Stress long gestures with high-frequency updates, rapid Begin/Cancel cycles, many entities, hierarchy depth, repeated Undo/Redo, and viewport teardown. Verify bounded history growth, no stale preview leakage, no unbounded retained callbacks, and stable numerical results.

### Test quality requirements

Tests must use deterministic fixtures and explicit assertions. Do not rely on timing sleeps, renderer screenshots, or the existence of test filenames as proof. Register every executable test with CTest and report only tests actually built and run in the relevant environment.

## 12. Build and integration contract

The public include path is:

`GPlatform/Studio/ViewportTools/TransformGizmoController.hpp`

The module target is:

`GPlatform::ViewportTools`

The implementation must compile as C++20 and expose only the required public include directories and dependencies. TransformSystem implementation ownership should remain with its own Level 3 target; ViewportTools should link that target rather than compile another system's implementation source into its own library.

The module must be included in the project's supported build, test, install and package-export paths. Public headers must be self-contained and compile in a minimal translation unit. Build definitions and platform macros must follow repository-wide policy rather than leak unnecessarily to downstream consumers.

## 13. Completion criteria

The controller is ready for production integration only when:

- The state machine and public API are documented and enforced.
- Coordinate spaces and transform composition are unambiguous.
- Preview is isolated, immutable, session-scoped and safely cleared.
- Commit produces one authoritative reversible scene command.
- Undo/Redo are lifetime-safe and never recreate invalid targets.
- Numerical edge cases and hierarchy transforms are covered by real tests.
- Failure paths preserve scene/history consistency.
- Thread-affinity and callback behavior are explicit.
- CMake, install/export and package integration are verified.
- The viewport host uses this controller as the sole transform-gizmo mutation path.

## 14. Related contracts

- `../TransformGizmoController.hpp` — public controller interface.
- `../../../../../../Level_3_3D_World_and_Scenes/TransformSystem/include/GPlatform/Transform/TransformSystem.hpp` — transform operations.
- `../../../../../../Level_3_3D_World_and_Scenes/TransformSystem/include/GPlatform/Transform/TransformComponent.hpp` — local transform representation.
- `../../../../../../Level_3_3D_World_and_Scenes/ECSWorld/include/GPlatform/Scene/World.hpp` — entity identity and component ownership.
- `../../../../SceneChangeHistory/include/GPlatform/Scene/SceneChangeHistory.hpp` — reversible scene command history.
- `../../../README.md` — ViewportTools module overview and ownership boundaries.

Relative links are navigational aids; repository architecture and target names remain authoritative.
