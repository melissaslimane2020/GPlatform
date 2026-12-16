# Scene Change History Contract

## Command model

A `SceneChangeCommand` describes one reversible operation using a type, target ID, property, human-readable description, and two callbacks. Both callbacks must validate that the target still exists in the expected world/generation and return false when the operation cannot safely be performed.

`MakeScenePropertyChange` creates a property-level command from before/after values and a writer callback.

## State transitions

- `Apply`: validates and executes a command, then appends one history entry.
- `ApplyBatch`: executes a sequence as one entry. If an operation fails, prior operations are undone in reverse order and the history cursor is unchanged.
- `Undo`: undoes the current entry in reverse operation order.
- `Redo`: reapplies the next entry in forward order.
- New edits after Undo remove the abandoned redo branch.
- `MarkSaved` records the current logical state; `IsModified` compares the current state identity to that saved identity.
- `Clear` removes retained entries and optionally marks the new empty state as saved.

## Capacity and state identity

Capacity is clamped to at least one entry. When the limit is exceeded, the oldest entry is discarded while the cursor and retained state identities are adjusted. State identities distinguish edits even when the visible scene values happen to match.

## Failure behavior

Callbacks are exception-contained and treated as failed when they throw. A failed ApplyBatch compensates the successful prefix. A failed Undo/Redo attempts to restore the operations already changed by that attempt and leaves the history cursor unchanged. Compensation callbacks can themselves fail; callers should surface such failures and reconcile the scene rather than assuming an external write can always be reversed.

## Threading and persistence

The current implementation is not internally synchronized. Access an instance from its owning editor/scene thread or provide external synchronization. Entries retain callbacks in memory and are not serialized. Persistent audit logs and scene snapshots have separate ownership and data contracts.
