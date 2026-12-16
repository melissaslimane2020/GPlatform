# Geometry Undo/Redo — System 42

## Snapshot contract

A history entry represents one completed mesh edit and contains the complete mesh state immediately before and immediately after the edit. The implementation stores value snapshots rather than inverse geometric operations, so undo restores topology and editor selection together with vertex positions.

## Cursor semantics

The cursor divides history into undoable entries before it and redoable entries at or after it. Undo assigns the before snapshot and moves the cursor backward. Redo assigns the after snapshot and advances it. A new commit from an undone state truncates the redo suffix.

## Capacity and lifecycle

History has a configurable maximum entry count. When full, adding an entry removes the oldest one. Capacity zero disables recording. Clear removes all entries and resets the cursor.

## Constraints

Snapshots copy the full mesh, so memory use scales with geometry size and retained entry count. Compression, delta snapshots, persistent history, cross-object atomic transactions, and automatic UI command routing are not implemented by this module. They must be added here rather than implemented as parallel geometry history elsewhere.
