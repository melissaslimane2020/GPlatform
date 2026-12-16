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

- `GameSessionController.hpp`

The controller implementation is header-only. The editor scene remains the source document; the runtime scene is a separately loaded snapshot owned by the active session.
