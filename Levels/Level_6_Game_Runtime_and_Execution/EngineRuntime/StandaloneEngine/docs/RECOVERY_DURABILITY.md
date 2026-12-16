# Journal and snapshot recovery guarantees

## Journal file-size guard
`CrashRecoveryOptions::maximum_journal_bytes` defaults to 256 MiB. Recovery obtains the file size and rejects a larger file before allocating the read buffer or modifying the file. An oversized journal is left byte-for-byte intact for offline inspection. Appends are also rejected before writing when they would cross the configured limit. The whole-file limit is independent of the per-record limit.

## Replay and CRC32 integrity
Recovery validates each complete frame's magic, bounded payload length, CRC32, monotonically increasing sequence, operation, and key/value lengths. Replay is built in a private candidate map. Candidate state and sequence are published only after the complete log prefix has passed validation. A CRC mismatch or malformed complete frame therefore leaves the live store closed with an empty published state; a validated prefix is never exposed as a recovered application state.

An incomplete final header or payload is treated as a torn tail. Only that incomplete suffix is truncated; all preceding complete, validated records remain recoverable. Corruption in a complete frame is not treated as a torn tail and is not silently skipped.

## Append and sync failures
A record changes in-memory state and advances the sequence only after append, file synchronization, and (for first creation) directory synchronization succeed. On an append/sync failure, the store closes itself and attempts to restore the file to its pre-append length; failure to confirm rollback is reported as an I/O error. The store must be reopened and recovered before further writes.

The append and sync callbacks in `CrashRecoveryOptions` are deterministic fault-injection seams for tests. Production callers should leave them empty.

## Atomic engine snapshot restoration
Before applying any subsystem snapshot, the runtime validates every target entry and captures rollback state for every subsystem. If application fails, rollback includes the subsystem whose restore operation returned the error, because an implementation may mutate state before reporting failure. Runtime counters, RNG state, health, and fault metadata are published only after all subsystem state applications succeed.

Atomicity depends on each subsystem's `capture_state` and `restore_state` implementations being complete and capable of restoring their captured state. If rollback itself fails, the runtime reports an explicit incomplete-rollback error; external side effects or uncooperative subsystem state cannot be guaranteed undone.

## Durability limits
A successful file flush (`fsync` on POSIX or `FlushFileBuffers` on Windows) requests that the operating system flush file data and metadata according to the platform and filesystem contract. It is not an absolute guarantee against every controller cache, firmware defect, filesystem bug, network filesystem behavior, device failure, or power-loss scenario. Directory synchronization is used on POSIX when creating a new journal; the current Windows directory-sync path is intentionally a no-op.

Closing and reopening a process tests application-level replay and process-crash behavior. It does not simulate sudden power loss, torn device writes, volatile hardware caches, or physical media failure. Those guarantees require controlled power-cut testing on the actual target hardware and storage stack.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
