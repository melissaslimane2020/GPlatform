# Geometry Undo/Redo — System 42

## Sole authoritative ownership

This directory is the one and only authoritative home for GPlatform geometry undo/redo. The public API, snapshot-history implementation, build target, tests, and documentation are owned here. No geometry undo/redo class or implementation remains in Mesh Editing, Primitive Factory, Scene Manager, or another module.

## Public API

- `GPlatform/Modeling/Geometry/UndoRedoStack.hpp` — bounded snapshot history via `Commit`, `Undo`, `Redo`, `CanUndo`, `CanRedo`, `Size`, `Capacity`, and `Clear`.

## State model

- Each committed edit stores complete before/after `Mesh` value snapshots.
- Snapshots preserve mesh name, vertices and normals, polygon faces, edges, triangulated indices, component selections, and selection mode.
- Undo restores the exact pre-edit snapshot; Redo restores the exact post-edit snapshot. Both operations prepare a temporary copy and publish it with a no-throw swap, so allocation failure leaves the live mesh and history cursor unchanged.
- A commit after Undo invalidates the abandoned redo branch only after the replacement snapshots and required vector capacity have been prepared successfully; allocation failure preserves the old redo branch.
- Capacity is configurable (default 128); oldest entries are discarded when exceeded. Capacity zero disables history. This is an entry-count limit, not a byte budget; large-mesh tests exercise retention pressure, while strict byte-budget enforcement remains unimplemented.
- This is an in-memory history primitive. Persistent history serialization, multi-object atomic transactions, and automatic editor command wiring are not claimed.

## Architecture and professional roadmap

See [ARCHITECTURE_AND_ROADMAP.md](docs/ARCHITECTURE_AND_ROADMAP.md) for the audited baseline, gap analysis, target architecture, integration contracts, validation strategy, and phased production roadmap. Planned capabilities in that document are explicitly distinguished from implemented behavior.

## Layout

- `include/` — sole public API.
- `src/` — sole implementation.
- `tests/` — snapshot round-trips, undo/redo, branch invalidation, count-capacity eviction, large-mesh retention, long operation sequences, allocation-failure atomicity, and clear tests.
- `docs/GEOMETRY_UNDO_REDO.md` — state and lifecycle contract.
- `CMakeLists.txt` — standalone target, installation, and test registration.

## Integration boundary

The module consumes the canonical mesh data model from `GPlatform::PrimitiveFactory` and exports `GPlatform::GeometryUndoRedo`. Mesh editing tools and editor viewports are clients; they must not own a second geometry history implementation. Scene-level history remains the responsibility of Level 3.

This migration changes source ownership and build registration only. It does not claim build, test, runtime, or visual verification. No GitHub Actions workflow is started.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 4 may depend on systems in Level 4 and all lower levels (Levels 1 through 3). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
