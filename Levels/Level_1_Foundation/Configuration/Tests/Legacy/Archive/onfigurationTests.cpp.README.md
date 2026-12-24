# onfigurationTests.cpp — Archived Configuration Smoke-Test Contract

## 1. Document identity

| Property | Value |
|---|---|
| Source | `Tests/Legacy/Archive/onfigurationTests.cpp` |
| Module | Level 1 — Foundation / Configuration |
| Classification | Archived legacy test source |
| Current build status | Excluded from the modern Configuration test targets |
| Current public API owner | `GPlatform::Configuration` |
| Primary replacement evidence | `Tests/Unit/ConfigurationServiceTests.cpp`, `Tests/Unit/ConfigurationSchemaContractTests.cpp`, `Tests/Compatibility/ConfigurationFormatMigrationTests.cpp`, and the dedicated Security tests |
| This document | `Tests/Legacy/Archive/onfigurationTests.cpp.README.md` |

The source name is preserved exactly as it exists in the repository. Its missing initial **C** is a historical filename defect, not a naming convention to copy into new files. Do not rename, move, compile, or reactivate this archived source as part of a documentation-only change.

## 2. Purpose and correct interpretation

This file is a compact historical smoke test for an earlier Configuration facade. It records a small end-to-end path through configuration path parsing, rule definition, value assignment and retrieval, transaction commit, snapshot serialization, and deserialization.

Its proper value is historical: it illustrates the minimum sequence that an early configuration implementation was expected to support. It is **not** a specification of the modern Configuration API, a complete regression suite, proof of persistence durability, or evidence that the current product passes these behaviors.

The modern system is owned by `GPlatform::Configuration`. Its active tests must exercise the current public interfaces and production implementations. The archive must remain passive evidence and must not become a second test framework or a compatibility layer.

## 3. Desired contract if this smoke-test intent is migrated

If the historical intent is ever worth retaining, migrate the scenarios into the appropriate active tests. Do not modernize this archived file in place. A migrated test should establish the following contracts through the current public API.

### 3.1 Path parsing and identity

- Parse a valid dotted key such as `graphics.vsync` into an immutable, well-defined sequence of segments.
- Reject empty paths, leading or trailing separators, empty segments, invalid characters, excessive depth, and inputs beyond documented size limits.
- Preserve exact key identity and document case-sensitivity and normalization rules.
- Never permit malformed paths to alias valid settings.
- Return structured errors; malformed user input must not terminate the test process.

### 3.2 Schema and rule definition

- Define a rule against a valid canonical path and a supported value type.
- Reject duplicate or conflicting definitions deterministically, unless the public contract explicitly defines replacement semantics.
- Validate defaults, constraints, required status, mutability, scope, and applicable version metadata.
- Reject a value whose runtime type does not match the schema.
- Validate cross-field and domain constraints where the schema supports them.
- Ensure failed schema changes do not partially mutate the live configuration state.

### 3.3 Values and service behavior

- Exercise the modern `ConfigurationService`, not a removed facade or compatibility header.
- Verify set/get behavior, missing-key behavior, type preservation, and deterministic error reporting.
- Confirm that a failed write leaves the previously committed value and revision unchanged.
- Verify that snapshots are coherent and represent one logical revision.
- Ensure secret values are never exposed through ordinary diagnostics, logs, events, test failure messages, or serialized plaintext.
- Keep test fixtures isolated; no test may depend on a developer's real configuration directory or machine-specific state.

### 3.4 Transaction semantics

- Begin a transaction from a known service state and stage multiple changes.
- A successful commit must publish the complete transaction atomically and advance the revision according to the documented revision contract.
- A rejected, cancelled, stale, or conflicting transaction must not publish a partial subset.
- Verify transaction lifecycle states, including committed, rejected, cancelled, and already-finalized behavior.
- Verify read/write conflict detection and the behavior of concurrent transactions.
- Confirm rollback and cleanup on every failure path.
- Do not assume that a transaction is committed merely because staging operations succeeded.

### 3.5 Serialization and deserialization

- Serialize a coherent snapshot using the current serializer and documented format version.
- Deserialize the result and verify semantic equality, including supported metadata—not merely the number of keys.
- Test booleans, integers, floating-point values, strings, nested objects, arrays, empty values, and boundary values supported by the format.
- Reject malformed, truncated, oversized, unsupported-version, duplicate-key, and structurally invalid input without undefined behavior or partial publication.
- Define and test deterministic encoding where deterministic output is part of the format contract.
- Keep format compatibility tests separate from ordinary serializer unit tests.
- Never treat successful in-memory serialization as proof that a file was durably persisted.

### 3.6 Persistence and recovery boundary

The historical source only serializes and deserializes a snapshot in memory. It does not prove file-store correctness. Any migrated persistence coverage must separately test the current store implementation for:

- Atomic replacement and preservation of the last committed snapshot.
- Unique temporary files and safe concurrent writers.
- Cross-process locking and stale-revision conflict rejection.
- Snapshot format-version persistence and migration.
- Integrity/authentication verification before data is trusted.
- Private file and directory permissions, including symlink and path-traversal rejection.
- Flush and durability behavior on supported platforms.
- Recovery from missing, corrupt, truncated, or partially published primary files and valid backups.
- Fault injection at each persistence stage, cleanup after failure, and restart recovery.

Use the active persistence, backup, recovery, and compatibility tests for these guarantees. Do not add them to this archived smoke test.

## 4. Required test quality

A migrated test must be deterministic, isolated, repeatable, and diagnostic.

- Use explicit test assertions or the repository's approved test framework; do not rely on `assert` if the build may define `NDEBUG`.
- Every fixture must have unique temporary paths and deterministic cleanup.
- Avoid sleeps and timing assumptions. Use synchronization primitives for concurrency tests.
- Avoid global mutable state and order-dependent tests.
- Check both the expected result and the unchanged state after rejected operations.
- Use bounded inputs and explicit timeouts for tests involving threads, processes, or I/O.
- Never log secret material or include it in assertion text.
- Distinguish unit, integration, concurrency, failure-recovery, security, and compatibility coverage.
- A test name and report must describe only what the test actually executes.

## 5. Coverage boundaries and ownership

The archive's historical smoke-test topics map to current ownership as follows:

| Historical concern | Correct modern owner |
|---|---|
| Configuration path parsing and service behavior | `Tests/Unit/ConfigurationServiceTests.cpp` |
| Schema/type contracts | `Tests/Unit/ConfigurationSchemaContractTests.cpp` |
| Current file-format compatibility and migration | `Tests/Compatibility/ConfigurationFormatMigrationTests.cpp` |
| Secret protection and secure value handling | `Tests/Security/ConfigurationSecretStorageTests.cpp` |
| Authentication and tamper detection | `Tests/Security/ConfigurationAuthenticatorTests.cpp` |
| Authorization and security audit behavior | `Tests/Security/ConfigurationAuthorizationAuditTests.cpp` |
| Backup, revision binding, and selective restore | `Tests/Security/ConfigurationBackupRepositoryTests.cpp` |
| Durable audit records | `Tests/Security/ConfigurationAuditStoreTests.cpp` |
| Platform-private paths and permission boundaries | `Tests/Security/ConfigurationPlatformPathTests.cpp` |
| Apply cancellation and rollback | `Tests/Unit/ConfigurationApplyCancellationTests.cpp` |

This mapping is an ownership guide, not a claim that every behavior in each row is fully covered. The authoritative classification is `Tests/TEST_MATRIX.md`; the authoritative build registration is `Tests/CMakeLists.txt`.

## 6. Build-system and archive rules

- Files under `Tests/Legacy/Archive/` are historical sources and are not active product tests.
- Do not add this file to `add_executable`, `add_test`, object libraries, or aggregate test targets.
- Do not restore removed `GPlatform::Core` configuration headers or targets to make this source compile.
- Do not introduce compatibility shims solely for this archived source.
- New or migrated tests must link to `GPlatform::Configuration`.
- Any new active test source must be added to `Tests/TEST_MATRIX.md` and registered consistently in `Tests/CMakeLists.txt` in the same change.
- Keep the archived source and its documentation clearly labelled as non-authoritative for modern behavior.

## 7. Acceptance criteria for a future migration

A migration of the useful intent is acceptable only when all applicable conditions hold:

1. The test uses only supported current public Configuration interfaces.
2. The test is placed in the correct active test category.
3. It is registered in CMake and represented in the test matrix.
4. It verifies observable behavior and failure-state invariants, not implementation details alone.
5. It has deterministic fixtures and cleanup.
6. It does not weaken security, persistence, transaction, or versioning guarantees to accommodate legacy behavior.
7. The relevant test target is built and executed in a supported environment.
8. The report records the exact command, platform/configuration, and actual result; unexecuted tests are explicitly reported as unverified.

## 8. What this archived source does not establish

The existence of this file does not establish:

- That it compiles against the current public API.
- That it is included in CTest or any active build.
- That modern transactions are atomic or concurrency-safe.
- That schema validation is complete.
- That serialization is a stable or versioned storage format.
- That data is saved durably to disk.
- That crash recovery, backup restoration, or cross-process coordination works.
- That secret values are protected.
- That the modern Configuration module passes any test suite.

Those claims require evidence from the corresponding active implementation and executed tests.

## 9. Maintenance policy

Keep this file only as historical evidence while the archive policy requires it. Update this README when the archive classification, replacement ownership, or test-matrix mapping changes. Do not update it to mirror transient implementation details.

If the historical scenario is no longer useful, the correct future cleanup is an explicit archive-retention decision reviewed alongside repository history and references—not silently reviving the test or deleting its context during an unrelated documentation task.

## 10. Repository references

- Module contract: `Levels/Level_1_Foundation/Configuration/README.md`
- Technical contracts: `Levels/Level_1_Foundation/Configuration/Documentation/TECHNICAL_CONTRACTS.md`
- Legacy compatibility policy: `Levels/Level_1_Foundation/Configuration/Documentation/LEGACY_COMPATIBILITY.md`
- Legacy test archive policy: `Levels/Level_1_Foundation/Configuration/Tests/Legacy/README.md`
- Active test inventory: `Levels/Level_1_Foundation/Configuration/Tests/TEST_MATRIX.md`
- Active test build registration: `Levels/Level_1_Foundation/Configuration/Tests/CMakeLists.txt`

---

**Status:** Documentation contract for an archived legacy source. It specifies the correct historical interpretation and the requirements for migrating its useful intent; it does not certify implementation completeness or test execution.
