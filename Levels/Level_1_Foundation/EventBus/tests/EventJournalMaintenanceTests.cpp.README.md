# EventJournalMaintenanceTests.cpp — Backup, Restore, and Rewrite Verification

## Scope

This executable covers the maintenance operations exposed by
`<GPlatform/Events/EventJournal.hpp>`:

- durable backup creation from a valid journal;
- refusal to overwrite an existing backup destination;
- restoration of a valid snapshot and reconstruction of the last sequence;
- rejection of malformed backup data without replacing the active journal;
- rewrite/compaction of an explicit ordered record snapshot;
- rejection of invalid rewrite input without destroying the prior journal;
- replay and reopen checks after maintenance operations.

The test intentionally uses only the public `EventJournal` API. It does not
claim to simulate power loss, storage-controller failure, or every platform's
atomic-rename semantics.

## Test data and isolation

A collision-resistant directory under the system temporary directory owns all
journal and backup files. The fixture removes that directory on scope exit.
Payloads are synthetic strings and contain no credentials or user data.

## Required assertions

1. Backup succeeds and publishes a readable snapshot.
2. A second backup to the same destination fails and leaves the first backup
   unchanged.
3. Restore returns the journal to the exact two-record snapshot captured by
   the backup, including type, payload, order, and contiguous sequence.
4. A malformed backup is rejected; the active journal remains replayable and
   retains its previous sequence and payload.
5. Rewrite replaces the active contents with the supplied ordered snapshot,
   assigning contiguous sequences starting at one.
6. An invalid rewrite (empty record type) fails without changing the active
   journal's sequence or readable contents.
7. After the journal object releases its process lock, a new instance can
   reopen the rewritten journal and replay its records.

## Build and execution

The target is registered as `EventJournalMaintenanceTests` in the EventBus
test CMake file and is included in the regular
`GPlatform.Events.*` CTest selection.

On the supported Windows development environment:

```powershell
cmake --build build --config Debug --target EventJournalMaintenanceTests
ctest --test-dir build -C Debug --output-on-failure -R "^GPlatform\\.Events\\.EventJournalMaintenanceTests$"
```

## Evidence boundary

Source inspection and CMake registration establish only that the test source
and target declaration exist. Compilation and execution must be reported
separately with the actual OS, compiler, configuration, command, and exit
status. This environment did not run the user's local Windows/MSVC build, so
runtime status must remain **NOT RUN** until the user executes it locally.
