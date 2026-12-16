# Geometry Undo/Redo — System 42

## Snapshot contract

A history entry represents one completed mesh edit and contains the complete mesh state immediately before and immediately after the edit. The implementation stores value snapshots rather than inverse geometric operations, so undo restores topology and editor selection together with vertex positions.

## Cursor semantics

The cursor divides history into undoable entries before it and redoable entries at or after it. Undo assigns the before snapshot and moves the cursor backward. Redo assigns the after snapshot and advances it. A new commit from an undone state truncates the redo suffix.

## Capacity and lifecycle

History has a configurable maximum entry count. When full, adding an entry removes the oldest one. Capacity zero disables recording. Clear removes all entries and resets the cursor.

## Constraints

Snapshots copy the full mesh, so memory use scales with geometry size and retained entry count. Compression, delta snapshots, persistent history, cross-object atomic transactions, and automatic UI command routing are not implemented by this module. They must be added here rather than implemented as parallel geometry history elsewhere.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 4 may depend on systems in Level 4 and all lower levels (Levels 1 through 3). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
