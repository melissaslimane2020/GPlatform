# Game Session Controller

System 52 — Game Runtime and Execution.

This directory is the sole authoritative location for the Game Session Controller implementation.

## Responsibilities

- Start and stop an isolated play session without mutating the editor-authored scene.
- Create a disposable runtime scene snapshot and own its lifetime.
- Switch input context between Game and Editor.
- Advance the runtime frame pipeline and expose interpolation and diagnostics.
- Coordinate gameplay systems, runtime plugins, and scene-runtime synchronization.
- Reject invalid starts and prevent stopping while a frame is executing.

## Canonical implementation

- `include/GPlatform/Runtime/GameSessionController.hpp`

The controller implementation is header-only. The editor scene remains the source document; the runtime scene is a separately loaded snapshot owned by the active session.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
