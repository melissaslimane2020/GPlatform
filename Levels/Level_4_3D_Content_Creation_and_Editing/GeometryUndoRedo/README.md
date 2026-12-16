# Geometry Undo/Redo — System 42

## Sole authoritative ownership

This directory is the one and only authoritative home for GPlatform geometry undo/redo. The public API, snapshot-history implementation, build target, tests, and documentation are owned here. No geometry undo/redo class or implementation remains in Mesh Editing, Primitive Factory, Scene Manager, or another module.

## Public API

- `GPlatform/Modeling/Geometry/UndoRedoStack.hpp` — bounded snapshot history via `Commit`, `Undo`, `Redo`, `CanUndo`, `CanRedo`, `Size`, `Capacity`, and `Clear`.

## State model

- Each committed edit stores complete before/after `Mesh` value snapshots.
- Snapshots preserve mesh name, vertices and normals, polygon faces, edges, triangulated indices, component selections, and selection mode.
- Undo restores the exact pre-edit snapshot; Redo restores the exact post-edit snapshot.
- A commit after Undo invalidates the abandoned redo branch.
- Capacity is configurable (default 128); oldest entries are discarded when exceeded. Capacity zero disables history.
- This is an in-memory history primitive. Persistent history serialization, multi-object atomic transactions, and automatic editor command wiring are not claimed.

## Layout

- `include/` — sole public API.
- `src/` — sole implementation.
- `tests/` — snapshot, undo/redo, branch invalidation, capacity, and clear tests.
- `docs/GEOMETRY_UNDO_REDO.md` — state and lifecycle contract.
- `CMakeLists.txt` — standalone target, installation, and test registration.

## Integration boundary

The module consumes the canonical mesh data model from `GPlatform::PrimitiveFactory` and exports `GPlatform::GeometryUndoRedo`. Mesh editing tools and editor viewports are clients; they must not own a second geometry history implementation. Scene-level history remains the responsibility of Level 3.

This migration changes source ownership and build registration only. It does not claim build, test, runtime, or visual verification. No GitHub Actions workflow is started.
