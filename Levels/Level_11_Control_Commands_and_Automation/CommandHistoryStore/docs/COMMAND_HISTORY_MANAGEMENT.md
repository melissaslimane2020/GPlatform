# Command History Management

`CommandHistoryStore` is the durable audit history for scene command submissions. `SceneCommandProcessor::Apply` writes one record for every completed submission, including parser/preflight rejection, target-resolution failure, successful execution, and transaction rollback.

## Storage and format

- Default location: `%LOCALAPPDATA%/GPlatform/CommandHistory.gph` on Windows, independent of the editor's launch directory. If `LOCALAPPDATA` is unavailable, it falls back to `Saved/CommandHistory.gph` under the current working directory. Parent directories are created on first write.
- The file is append-only and uses a versioned `GPH1` header plus length-prefixed records. This preserves UTF-8 text, Arabic instructions, embedded newlines, and diagnostics without delimiter ambiguity.
- Each record stores a monotonically assigned ID, Unix timestamp in milliseconds, original command text, selected entity ID, outcome, parsed/applied/rejected counts, summary, and diagnostic messages.
- A partially written final frame is ignored when reading; malformed complete frames and unsupported headers are reported as errors rather than silently interpreted.
- Writes are flushed before `Append` reports success. A storage failure does not undo an already committed scene edit; it is surfaced in the returned command report as a diagnostic and warning.

## Runtime API

`CommandHistoryStore` supports:
- `Append(record)`: persist a command execution result.
- `ReadAll()`: reload the full ordered history after editor restart.
- `Search(text)`: case-insensitive filtering over command text, target ID, and summary.
- `Clear()`: explicitly clear the persisted history.
- `FilePath()` and `DefaultPath()`: inspect the active storage location.

Each editor process uses a mutex to serialize in-process access. The store is not a multi-process database; do not open the same history file for concurrent writes from multiple editor processes.

## Verification

`Levels/Level_11_Control_Commands_and_Automation/CommandHistoryStore/tests/CommandHistoryStoreTests.cpp` verifies append, stable ordering/IDs, reload through a new store instance, UTF-8 Arabic command preservation, diagnostics, case-insensitive search, and clear. It is registered as `GPlatform.CommandHistoryStore` when `GPLATFORM_BUILD_TESTS=ON`.

The test has been added but has not been executed in this environment. No build, runtime, or visual validation is claimed.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 11 may depend on systems in Level 11 and all lower levels (Levels 1 through 10). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
