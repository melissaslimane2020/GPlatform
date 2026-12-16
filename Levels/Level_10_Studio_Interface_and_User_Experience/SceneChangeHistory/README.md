# Scene Change History — System 98

## Authority

This directory is the sole authoritative home of GPlatform's Scene Change History system. Its public API, implementation, tests, build target, and documentation live here. No second implementation or test copy is maintained elsewhere in the repository.

## Responsibilities

- Record reversible scene edits with stable target identifiers.
- Apply a single edit or a grouped transaction as one history step.
- Undo and redo edits in deterministic reverse/forward order.
- Compensate already-applied operations when a batch fails.
- Discard the redo branch when a new edit is committed after Undo.
- Bound in-memory history by a configurable capacity.
- Expose history records, cursor counts, and saved/modified state.
- Reject incomplete commands and safely contain exceptions raised by callbacks.

## Layout

- `include/GPlatform/Scene/SceneChangeHistory.hpp`: header-only public API and implementation.
- `tests/SceneChangeHistoryTests.cpp`: behavioral tests for apply, batch, undo, redo, branching, failure compensation, and clearing.
- `docs/SCENE_CHANGE_HISTORY.md`: behavioral and integration contract.
- `CMakeLists.txt`: standalone interface target and optional test registration.

## Integration

Link `GPlatform::SceneChangeHistory` and include `GPlatform/Scene/SceneChangeHistory.hpp`. Each editor or scene context should own its own `SceneChangeHistory` instance. Construct commands with stable entity/object identifiers and generation-aware callbacks; callbacks must resolve and validate the live target before writing. Do not capture transient raw scene-object pointers.

The history is in-memory and scoped to the lifetime of its owning history instance. Durable command auditing and differential scene snapshots are separate systems and are not silently substituted for undo/redo state.

## Build and tests

The root project adds this module as a subdirectory. When `GPLATFORM_BUILD_TESTS=ON`, the module registers `GPlatform.SceneChangeHistory` from its own test source.
