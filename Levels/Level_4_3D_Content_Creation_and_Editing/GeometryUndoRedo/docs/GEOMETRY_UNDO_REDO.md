# Geometry Undo/Redo — System 42

## Snapshot contract

A history entry represents one completed mesh edit and contains the complete mesh state immediately before and immediately after the edit. The implementation stores value snapshots rather than inverse geometric operations, so undo restores topology and editor selection together with vertex positions.

## Cursor semantics

The cursor divides history into undoable entries before it and redoable entries at or after it. Undo restores the before snapshot and moves the cursor backward only after restoration succeeds. Redo restores the after snapshot and advances the cursor only after restoration succeeds. A new commit from an undone state truncates the redo suffix only after the new snapshots and required vector capacity have been prepared successfully.

## Failure atomicity

Undo and Redo first copy the selected snapshot into a temporary mesh. The live mesh is replaced by a no-throw swap only after the copy succeeds. An allocation/copy failure therefore leaves both the live mesh and history cursor unchanged.

Commit prepares both value snapshots and reserves the required command-vector capacity before truncating a redo suffix. A failure while preparing the new command leaves the existing history, including its redo branch, unchanged. The implementation requires no-throw Mesh move construction and move assignment so vector publication/eviction cannot fail after branch mutation begins.

## Capacity and lifecycle

History has a configurable maximum entry count. When full, adding an entry removes the oldest one. Capacity zero disables recording. Clear removes all entries and resets the cursor. The capacity is an entry-count bound, not a byte-accurate memory budget: each entry owns complete before/after mesh copies, so actual retained memory depends on mesh sizes and allocator capacity. Large-mesh stress coverage exercises this retention/eviction boundary; a configurable byte budget and byte-accurate metrics remain future work.

## Constraints

Snapshots copy the full mesh, so memory use scales with geometry size and retained entry count. Compression, delta snapshots, persistent history, cross-object atomic transactions, and automatic UI command routing are not implemented by this module. A history entry limit must not be represented as a strict byte budget.

## Verification coverage

The focused system test covers empty history, exact representative snapshot round-trips, redo-branch replacement, capacity eviction, disabled history, clear, 512 sequential commits with repeated undo/redo, and large retained meshes. It also injects allocation failures into Commit, Undo, and Redo and verifies that the live mesh and cursor/redo availability remain unchanged before retrying successfully.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 4 may depend on systems in Level 4 and all lower levels (Levels 1 through 3). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
