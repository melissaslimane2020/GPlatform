# EventSchemaRegistryPersistenceTests.cpp — Normative Test Specification

## 1. Purpose and authority

This document defines the intended contract of
`tests/EventSchemaRegistryPersistenceTests.cpp`. It is a specification for
the test source, not a report of the source's current implementation and not a
description of current gaps.

The test is the owner-level regression suite for the durable event-schema
catalog implemented by `EventSchemaRegistry`. Its responsibility is to prove
that schema descriptors are validated, registered, versioned, persisted,
recovered, queried, compacted, backed up, restored and protected against
incompatible or conflicting history.

The suite must verify externally observable contracts through the public
EventSchemaRegistry and EventJournal APIs. It must not reach into private
members, duplicate the registry's serialization implementation, depend on
journal byte offsets, or treat an internal data structure as the public
contract.

The registry persists schema metadata and immutable version history. It does
not persist event instances, serialized event payloads, subscriber callbacks,
C++ object state, or application business data. Tests must keep that boundary
explicit.

## 2. Ownership and architectural boundary

The test belongs to Level 1 Foundation / EventBus because the schema registry
is part of the EventBus public contract and is implemented by
`GPlatform::Events::EventSchemaRegistry`.

Canonical implementation and contract sources:

- `include/GPlatform/Events/EventSchemaRegistry.hpp` — registration,
  validation dispatch, compatibility evaluation, descriptor lookup,
  snapshots and durable-catalog operations.
- `include/GPlatform/Events/EventSchema.hpp` — schema descriptor model,
  field metadata, compatibility modes, data classification, deletion policy,
  descriptor validation and the `EventSchema<T>` customization point.
- `include/GPlatform/Events/EventJournal.hpp` and
  `src/EventJournal.cpp` — checksummed append-only storage, sequence
  validation, process ownership lock, recovery, replay, backup, restore,
  atomic rewrite and storage metrics.
- `tests/CMakeLists.txt` — active test registration, warning policy,
  C++20 requirement and sanitizer integration.
- `EventBus/CMakeLists.txt` — exported target, module test options and
  optional analysis profiles.

The executable must link only the owning exported target
`GPlatform::Events`. It must not compile EventJournal or registry
implementation sources a second time, link unrelated Level targets, or
introduce a duplicate schema catalog implementation.

The test is a deterministic component-level persistence test. It is not a
distributed transport test, EventBus dispatch test, application integration
test, benchmark, fuzz target, or hardware test. Those concerns belong to their
own suites.

## 3. Required observable invariants

The complete test suite must establish all of the following invariants.

### 3.1 Descriptor validity is a hard admission boundary

A descriptor must be rejected before it becomes active or durable if it
violates `EventSchemaDescriptor::Valid()`. Coverage must include
representative invalid cases from each meaningful validation category:

- Empty or reserved/unassigned schema name or owner.
- Zero version, zero payload limit, or out-of-range payload/context limits.
- Unknown compatibility, classification or deletion-policy enum values.
- Duplicate field names.
- Empty field names or types, embedded NUL bytes, and over-limit strings.
- Field classification more restrictive than the enclosing schema.
- Field retention metadata inconsistent with the deletion policy.
- Invalid or duplicate allowed-consumer entries, and invalid consumer limits.
- Confidential or Restricted descriptors without an explicit consumer
  allowlist.
- Durable descriptors without a valid retention period.
- Excessive field, enum, consumer or aggregate descriptor metadata sizes.

Tests should use small, focused invalid descriptors. Each rejection should
assert that registration fails and that no corresponding descriptor appears
in the registry snapshot or durable catalog. A malformed candidate must not
partially mutate the active registry.

### 3.2 Schema identity and version history are immutable

A schema is identified by its stable schema name, owner and version. The
registry must reject:

- A second runtime registration of an already registered C++ type/version.
- A non-increasing version for an existing schema identity.
- Reuse of a schema name by another C++ event type.
- Reuse of a schema name by a different owner.
- A descriptor whose name/version identity already exists in the durable
  catalog but whose complete encoded descriptor differs.
- A runtime descriptor that conflicts with an archived descriptor.

An identical historical descriptor may be recognized as the same immutable
identity where the public API permits it; a different descriptor must never
silently replace the historical one.

Tests must compare complete descriptors, not just version numbers. Relevant
metadata includes owner, compatibility, classification, payload limit,
durability, retention, deletion policy, allowed consumers, context limit,
field order and every field attribute.

### 3.3 Compatibility is directional and version-aware

The suite must distinguish all four compatibility modes:

- `Strict`: no cross-version compatibility is implied.
- `Backward`: the new consumer can read payloads produced by the older
  schema.
- `Forward`: the old consumer can read payloads produced by the newer
  schema.
- `Full`: both directions are supported.

For each supported direction, tests must prove the result using the public
`Compatible<T>(producerVersion, consumerVersion)` API. They must not infer
the reverse direction from a successful forward check.

Coverage must include:

- Optional fields added with safe defaults.
- Optional fields added without defaults where allowed by the directional
  contract.
- Newly required fields, both with and without defaults.
- Removed fields.
- Changed field types.
- Required/optional transitions.
- Enum-value narrowing and widening.
- Numeric minimum and maximum constraints.
- Schema-level and field-level classification changes.
- Missing producer or consumer versions.
- Equal versions and unknown C++ type mappings.

The tests must demonstrate that classification cannot be weakened through a
compatibility declaration. A new descriptor must not lower the schema
classification or any field classification relative to the historical
contract. A stricter classification is not automatically compatible if it
would expose data to a consumer that is not authorized to receive it.

The test event's validation customization must make version-specific behavior
observable. Exercise both the ordinary
`EventSchema<T>::Validate(value, error)` path and the version-aware
`Validate(value, version, error)` path when the customization provides both.
A version mismatch must fail rather than falling back to an unrelated
registered version.

### 3.4 Durable catalog recovery is complete and deterministic

A fresh registry opening an existing catalog with
`EnablePersistence(path, error)` must recover every valid historical
descriptor before it is used.

The recovered catalog must preserve every descriptor attribute, including
privacy and retention metadata. Recovery must not collapse history to only
the latest version.

The following public observations must agree after restart:

- `SnapshotAll()` contains every retained schema name/version pair exactly
  once.
- `Snapshot()` contains the latest descriptor for each schema name.
- `Find(name, version)` returns the exact historical descriptor.
- `Find(name)` returns the latest descriptor for that name.
- After the C++ type is registered against its stable schema name,
  typed lookup and `Descriptor<T>(version)` can resolve the recovered
  historical descriptors.
- `ConsumerAllowed<T>(version, consumer)` applies the allowlist stored for
  that exact historical version.
- `Compatible<T>(producer, consumer)` uses the recovered descriptors and
  retains directional semantics.
- Version-specific validation uses the registered validator for that version.

Recovery must be repeatable: opening, reading and closing the same catalog
multiple times must not append duplicate descriptors or alter their meaning.

### 3.5 Persistence enablement has an all-or-fail contract

Tests must cover enabling persistence on:

1. An empty path — must fail.
2. A registry with descriptors already registered in memory — the descriptors
   must be durably flushed before enablement is reported successful.
3. A registry with an existing valid catalog — historical descriptors must
   load before runtime descriptors are reconciled.
4. A registry that has already enabled persistence — a second enablement must
   fail without replacing the active journal.
5. A path whose journal cannot be opened or whose process lock is already
   held — enablement must fail cleanly.
6. A catalog containing malformed, conflicting or unexpected records —
   enablement must fail and must not expose a partially recovered catalog.

If a runtime descriptor and a persisted descriptor share the same identity,
their complete descriptor encodings must agree. A conflict must fail
enablement; the implementation must not choose one silently.

A failed enablement must leave the registry in a well-defined state. Tests
must prove that no partial descriptor history is presented as a successfully
enabled catalog. They should also verify that a failed attempt does not
corrupt or truncate the source journal.

### 3.6 Append outcomes must respect durable-commit semantics

The suite must treat `JournalAppendStatus` as a three-state result:

- `Committed`: the record is durably committed and may be reflected in
  active registry state.
- `NotCommitted`: the candidate was not committed and must not appear in
  the catalog.
- `DurabilityUncertain`: the caller must not report a successful durable
  registration or continue as though persistence were healthy.

Where fault injection is available through EventJournal, tests should cover
failure before a write and failure after the write but before the durability
flush. The expected registry behavior must follow the journal's reported
status, not an assumption that a successful stream write is a durable commit.

No test should simulate a storage failure by editing a live journal while an
EventJournal instance owns its process lock. Use isolated paths and the
supported fault-injection seam.

## 4. Compaction, backup and restore requirements

### 4.1 Compaction preserves the entire schema history

`CompactPersistence(backupPath, error)` must:

1. Require persistence to be enabled.
2. Create a durable, non-overwriting backup of the active journal before
   replacing it.
3. Encode the complete archived descriptor set.
4. Rewrite the active journal as a minimal snapshot without dropping any
   published schema version.
5. Preserve descriptor identity and all metadata.
6. Return failure if backup creation, descriptor encoding or journal rewrite
   fails.

The schema catalog is compatibility history, not an ordinary expiring cache.
Compaction must never delete an old version merely because a newer version
exists or because a descriptor has a retention value. Retention metadata
describes event-data governance; it is not permission to erase schema
contracts.

Tests must compare the full pre-compaction and post-compaction
`SnapshotAll()` sets and must reopen the compacted catalog in a new registry.
The reopened registry must observe the same versions and metadata.

### 4.2 Backup is an independent recovery artifact

The backup must be a separate file and must remain available after successful
compaction and after restore. A second backup attempt targeting an existing
file must not silently overwrite it.

Tests must verify that a backup is created before compaction changes the
active journal. The backup must contain a valid, replayable journal rather
than a copy that only exists as a pathname.

### 4.3 Restore reconstructs catalog state from the restored journal

`RestorePersistenceBackup(backupPath, error)` must require an enabled
registry and a valid backup. It must restore the journal, replay and validate
the complete descriptor stream, reject unexpected record types and duplicate
identities with conflicting content, and reconcile the restored history with
all runtime-registered descriptors.

After successful restore:

- The in-memory archived catalog must represent the restored descriptors.
- Runtime-registered descriptors must remain represented.
- Conflicting restored/runtime identities must cause failure.
- A new registry opening the restored active path must observe the same
  descriptor history.
- The backup file must remain intact.

Tests must include a valid restore and invalid/malformed backup cases. They
must not assume that a failed restore can be treated as a successful rollback
unless the public API explicitly guarantees that outcome.

## 5. Metadata preservation and privacy requirements

The descriptor is a governance contract as well as a structural schema. The
suite must prove exact round-trip preservation for:

- Schema-level `DataClassification`.
- Field-level classification for every field.
- Schema retention period.
- Per-field retention period.
- `EventDeletionPolicy`.
- `durable`.
- `allowedConsumers`, including order and exact values.
- `maxPayloadBytes` and `maxContextBytes`.
- Field names, types, required flags, default flags and default values.
- Enum values, numeric minimum and maximum constraints.
- Owner, schema name, version and compatibility mode.

The tests must prove that a Confidential or Restricted descriptor cannot
become less restrictive after persistence/recovery, compaction or restore.
A field must never be more classified than its enclosing schema. A descriptor
without an allowlist must not be accepted for classifications that require
explicit consumer authorization.

The suite must verify consumer authorization by exact schema version:
permitted consumers succeed; unlisted consumers fail; an unknown version
fails closed. An empty allowlist may represent unrestricted consumption only
for classifications for which the descriptor validity rules allow it.

Do not place real secrets, credentials, personal data or production payloads
in test fixtures. All names and values must be synthetic.

## 6. Snapshot and lookup contract

The suite must verify that the registry's public read APIs expose a coherent
view of both runtime registrations and archived history:

| API | Required behavior |
|---|---|
| `Find<T>()` | Latest runtime-registered descriptor for the C++ event type, or no value when the type has no active registration. |
| `Find<T>(version)` / `Descriptor<T>(version)` | Exact registered or archived version associated with the type's stable schema name. |
| `Find(name, version)` | Exact descriptor for the schema identity and version. |
| `Find(name)` | Latest version for that schema name. |
| `Snapshot()` | One latest descriptor per schema name. |
| `SnapshotAll()` | Complete unique history, ordered deterministically by schema name/version. |
| `ConsumerAllowed<T>(version, consumer)` | Exact-version allowlist decision; unknown descriptors fail closed. |
| `Compatible<T>(producer, consumer)` | Directional compatibility decision from the exact producer and consumer descriptors. |
| `StorageMetrics()` | Journal file byte count and modification timestamp when persistence is enabled; default metrics when it is not. |

Tests should assert complete descriptor equality with a dedicated comparison
helper. That helper must compare every public descriptor and field property;
it must not compare only a hand-picked subset that could allow a metadata
regression to pass unnoticed.

Snapshot order should be asserted only where the API's deterministic ordering
is part of the contract. Otherwise compare normalized identity-keyed sets
while still checking that there are no duplicates or omissions.

## 7. Journal integrity and recovery cases

The schema catalog delegates record framing and durability to EventJournal.
The registry suite must include focused integration cases that prove the
catalog rejects an invalid underlying journal rather than accepting partial
metadata.

At minimum, exercise:

- Unexpected record type in the schema catalog.
- Invalid descriptor encoding.
- Descriptor encoding that decodes but fails descriptor validation.
- Conflicting records with the same schema name/version.
- A schema name associated with conflicting owners.
- Checksum corruption.
- Non-contiguous sequence or invalid journal framing where a supported
  fixture can be constructed safely.
- Incomplete final record and the EventJournal tail-recovery contract.
- A backup that is corrupt or incomplete.

The expected distinction is important: an incomplete trailing write may be
handled by EventJournal's documented tail-recovery procedure after preserving
a backup; a checksum mismatch or structurally invalid complete record is
corruption and must not be silently truncated or accepted.

Prefer testing EventJournal's detailed corruption and crash-recovery matrix in
`EventJournalTests.cpp`. This suite should add only the catalog-specific
assertion that registry enablement fails when journal replay cannot provide a
valid schema history.

Do not duplicate the full journal binary-format test suite here.

## 8. Test fixture and isolation design

Every test case must own its own temporary directory and journal paths. Do
not use a single process-global filename shared by independent tests or
parallel test processes.

The fixture should:

- Create a uniquely named directory beneath
  `std::filesystem::temp_directory_path()`.
- Keep active catalog, backup and intentionally corrupted copies in that
  directory.
- Ensure no two test processes can collide on the same path.
- Remove temporary files and directories on both success and exception paths.
- Close all registries/EventJournal objects before deleting their files.
- Preserve a failing fixture only when the test framework has an explicit
  diagnostic-retention policy; otherwise clean it deterministically.

Use a small RAII temporary-directory helper with non-throwing cleanup.
Filesystem operations should use `std::error_code` where cleanup must not
throw during stack unwinding.

Each test should construct fresh registry instances for restart/recovery
assertions. A second object must not attempt to open a journal while the
first object still owns the journal's process lock. Scope the first registry
so its EventJournal is destroyed before constructing the recovery registry.

Use descriptive test functions or clearly separated test sections. A failure
must identify the invariant being tested, not merely report an unrelated
assertion at the end of a long scenario.

## 9. Assertions, determinism and failure diagnostics

The test executable must retain active checks in every supported build
configuration. The EventBus test CMake configuration explicitly undefines
`NDEBUG`; that behavior must remain intact.

Assertions must verify both positive and negative behavior:

- Successful registration, enablement, recovery, lookup, compatibility,
  compaction and restore.
- Rejection of invalid descriptors, duplicate identities, invalid
  compatibility transitions, conflicting history and unauthorized consumers.
- No partial catalog mutation after a rejected operation.
- No metadata loss after restart, compaction or restore.
- No duplicate historical entries.
- No accidental deletion of historical schema versions.

Every operation returning `bool` must have its result asserted. Every
operation returning an error string must check that the failure is
diagnosable; tests should avoid matching an entire implementation-specific
sentence unless the exact wording is itself a stable public contract.

Use deterministic event values, schema names and metadata. Do not use sleeps,
network access, environment-specific absolute paths, real external services,
or timing-sensitive assumptions. The only time-dependent values should be
those required by a lower-level journal contract, and those should be
controlled or bounded.

## 10. Recommended logical test matrix

The source should be organized so each contract can be understood and
diagnosed independently. The following matrix is the acceptance plan.

| Area | Essential scenarios | Required proof |
|---|---|---|
| Descriptor validation | Valid descriptor; invalid name/owner/version; invalid limits/enums; duplicate fields/consumers; invalid classification/retention combinations | Invalid descriptors never register or persist. |
| Registration identity | Duplicate version; duplicate type/name; conflicting owner; immutable same-version identity | No replacement, aliasing or partial mutation. |
| Compatibility | Strict, Backward, Forward, Full; optional/default/required fields; type, enum and numeric constraints | Correct direction only; classification never weakens. |
| Initial persistence | Enable empty catalog; enable after in-memory registration | All runtime descriptors are durably recorded. |
| Recovery | Reopen; multiple versions; complete metadata; repeated reopen | Exact, duplicate-free immutable history. |
| Validation dispatch | Registered version validators; unknown version; invalid old/new payload | Version-specific behavior is preserved. |
| Lookup and snapshots | Typed/name lookup; latest/all snapshots; missing entries | Exact historical and latest views. |
| Consumer policy | Allowed, denied, empty allowlist where valid, unknown version | Exact-version fail-closed authorization. |
| Failure handling | Empty path; second enable; lock/open failure; malformed record; conflicting catalog | Enablement fails without exposing partial success. |
| Compaction | Full history; backup collision; compacted reopen | No version or metadata loss. |
| Restore | Valid backup; malformed backup; runtime conflict; restored reopen | Restored state and active runtime registrations reconcile correctly. |
| Journal boundary | Incomplete tail vs checksum corruption | Only documented recoverable tails are repaired; corruption is rejected. |
| Metrics | Disabled persistence; enabled persistence; after append/compaction | Metrics are coherent and never fabricated. |

The matrix is a minimum, not a cap. Add a focused regression whenever a
catalog invariant or a bug class is introduced.

## 11. Non-goals and prohibited test behavior

This test must not:

- Test EventBus subscription ordering, queue scheduling, delivery retries,
  distributed transport, TCP, TLS, encryption providers or routing behavior.
- Treat schema registration as proof that an event payload has been persisted.
- Claim exactly-once event delivery or exactly-once external side effects.
- Depend on private registry containers or reimplement the registry's
  descriptor codec.
- Assume schema history expires because event data has a retention policy.
- Weaken a classification or bypass an allowlist to make a test pass.
- Ignore an error result from persistence, compaction or restore.
- Treat `DurabilityUncertain` as `Committed`.
- Open the same journal concurrently from two registry instances.
- Mutate a journal behind an open EventJournal object.
- Use fixed shared temporary filenames that make parallel execution unsafe.
- Add a second CMake registration for the same source.
- Compile EventJournal implementation directly into the test executable.
- Launch GitHub Actions or any repository workflow.

## 12. Build and execution contract

The source is registered by the existing EventBus test loop in
`tests/CMakeLists.txt` under the executable name
`EventSchemaRegistryPersistenceTests` and CTest name
`GPlatform.Events.EventSchemaRegistryPersistenceTests`.

It must:

- Compile as C++20.
- Link `GPlatform::Events`.
- Use the same warning policy as the other EventBus tests:
  `/W4 /permissive- /Zc:__cplusplus /UNDEBUG` on MSVC and
  `-Wall -Wextra -Wpedantic -UNDEBUG` on other supported compilers.
- Receive the selected EventBus sanitizer profile through
  `gplatform_events_apply_sanitizer`.
- Remain part of the ordinary EventBus test suite when
  `GPLATFORM_EVENTS_BUILD_TESTS` is enabled.
- Not require fuzzing, benchmarks, stress tests, network access or optional
  hardware.

A local verification run may configure/build the EventBus test target and run
the corresponding CTest case. This documentation task does not authorize
running a GitHub Actions workflow. Workflow execution remains a manual action
for the repository owner.

## 13. Acceptance criteria for changes to this test

A change to this test is complete only when:

1. The test describes and verifies the public durable schema-catalog contract.
2. Each published descriptor's complete metadata survives recovery,
   compaction and restore.
3. Historical versions remain immutable and available.
4. Compatibility direction and classification constraints are proved.
5. Failed persistence operations cannot be mistaken for successful commits.
6. Invalid or corrupt catalogs fail closed.
7. Backup and restore behavior is tested without destroying the only recovery
   artifact.
8. Temporary files and process locks are isolated and cleaned reliably.
9. The test remains registered exactly once with the owning EventBus target.
10. The test is deterministic, self-contained and independent of external
    services.
11. No test or documentation claims behavior that the public API does not
    guarantee.

The governing principle is simple: **the schema catalog is durable,
versioned governance history. Recovery, compatibility, privacy metadata and
backup/restore must preserve that history exactly; no operation may silently
weaken, replace or discard a published schema contract.**
