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

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 10 may depend on systems in Level 10 and all lower levels (Levels 1 through 9). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
