# ConfigurationAuditStoreTests — Security Test Contract

> **Document type:** normative target-state specification for the security test suite.
>
> This document defines what the test source must prove when the Configuration audit subsystem reaches its intended production contract. It is not a claim that the current implementation already provides these guarantees. A requirement described here remains unproven until an executable test exercises the real implementation and passes on the relevant platform.

## 1. Purpose

`ConfigurationAuditStoreTests.cpp` must be the security and reliability contract suite for the durable Configuration audit store. Its responsibility is broader than proving that a record can be appended and later read: it must establish that security-relevant decisions are recorded accurately, durably, privately, consistently, and in a form that can be investigated without exposing configuration values or secrets.

The suite must verify the real `ConfigurationAuditStore` contract and the production file-backed implementation. It must not substitute a fake store for the persistence path under test, mock away operating-system guarantees, or infer security from successful file creation alone.

The audit store is a security boundary and an evidence repository. It is not the Configuration value store, not the watcher/event stream, not a general application log, and not a place to serialize configuration payloads.

## 2. Scope and ownership

The suite owns tests for:

- audit-event validation and canonical representation;
- append semantics, record framing, and durability;
- recovery and rejection of malformed or truncated records;
- query boundaries, ordering, limits, and deterministic results;
- export correctness, privacy, and safe failure behavior;
- retention/pruning atomicity and recovery;
- concurrent writers/readers and process-level coordination;
- filesystem path, file type, ownership, permissions, and race resistance;
- tamper detection and integrity guarantees required by the production contract;
- error reporting that does not disclose sensitive data;
- the relationship between audit persistence and security-sensitive Configuration operations.

It must not claim to test the entire Configuration authorization policy, secret cryptography, backup repository, or platform keystore. Those have their own focused suites. This suite may include integration assertions at the audit-store boundary to prove that a security operation cannot proceed when its required audit record cannot be committed.

## 3. Normative event contract

Every persisted event must contain enough structured metadata to reconstruct the security-relevant action without storing the setting's value or secret material.

The event contract must cover, where applicable:

- event timestamp in a documented clock domain and unit;
- authenticated principal/subject identifier;
- organization and tenant scope;
- action identifier from a controlled vocabulary;
- resource identity or canonical configuration path;
- result: allowed, denied, succeeded, or failed (with any future states explicitly versioned);
- stable, bounded reason/error code;
- non-empty correlation/trace identifier for security-sensitive operations;
- Configuration revision associated with the decision or committed state;
- schema/record version and any required integrity metadata.

### 3.1 Validation

Tests must prove that the store rejects malformed or ambiguous events before persisting them. Cases include:

- unknown result enum values;
- missing mandatory identity, action, resource, or correlation fields where required;
- invalid UTF-8 or non-canonical identifiers where the contract requires UTF-8;
- embedded record delimiters, control characters, and separator ambiguity;
- oversized fields and aggregate event size beyond documented limits;
- invalid timestamp/revision combinations where prohibited;
- unsupported record versions;
- fields that attempt to carry raw configuration values, secret bytes, credentials, or unbounded diagnostic text.

Validation must be deterministic and must not silently rewrite a security-relevant identity or action. Any normalization must be documented, lossless where required, and covered by explicit tests.

### 3.2 Data minimization and redaction

Persisted records must never contain old/new configuration values, secret plaintext, decrypted secret buffers, access tokens, cryptographic keys, or serialized snapshots. Tests must search the raw on-disk bytes, query results, export output, and returned errors for distinctive sentinel values supplied only as forbidden test payloads.

Redaction must be structural, not dependent only on masking a few known key names. Error messages must use stable codes and safe context; they must not echo attacker-controlled input or file contents.

## 4. Append and durability contract

The append operation must have a precise success/failure contract:

- Success means the complete record has been written and the configured durability boundary has been reached.
- Failure must not be reported as success if only a prefix was written or the durability operation failed.
- A failed append must not leave a later reader interpreting a partial record as a valid event.
- Each record must have unambiguous framing, bounded length, and an explicit version.
- Concurrent appends must not interleave bytes or produce mixed records.
- The store must define whether it supports multiple processes; if it does, process-level locking/append guarantees must be tested rather than inferred from an in-process mutex.
- Ordering guarantees must be explicit. If wall-clock timestamps can move backwards, sequence/order metadata must disambiguate append order.

Required scenarios include empty store, one event, many events, large-but-valid event, maximum permitted field sizes, repeated identical events, write interruption, short writes, disk-full simulation, permission loss, file-handle failure, flush/fsync failure, and reopening the store after each failure class.

The tests must distinguish a durable append from a successful buffered stream write. Platform-specific durability primitives and their failure paths must be exercised through real adapters or narrowly scoped injectable OS-operation seams that preserve the production code path.

## 5. Record integrity and tamper evidence

The production contract must define whether the audit file is merely corruption-detecting or cryptographically tamper-evident. A checksum alone is not proof against an attacker who can rewrite both data and checksum.

Where production mode requires tamper evidence, tests must prove:

- records are authenticated using a protected key or an equivalent approved mechanism;
- authentication binds the record version, sequence/order metadata, event bytes, and relevant store identity;
- modification, deletion, insertion, reordering, truncation, and record substitution are detected;
- key absence, wrong key, key rotation, and unsupported authentication versions fail closed;
- verification failure does not return a partial result as trustworthy history;
- no plaintext key is written to the audit file, diagnostics, or exported records.

If a hash chain or authenticated checkpoint is used, tests must cover chain continuity, checkpoint recovery, rollback to an older valid file, and truncation at every record boundary. The implementation must document the threat model: an attacker with control of both the file and the authentication key may exceed the protection offered by a local file store.

## 6. Query contract

Queries must be deterministic, bounded, and safe:

- inclusive/exclusive timestamp boundaries must be explicitly specified and tested;
- an open-ended upper bound must have a documented representation;
- ordering must be stable and documented (normally append/sequence order);
- limit zero and non-zero limits must have unambiguous semantics;
- empty, missing, unreadable, and corrupt stores must be distinguishable according to the API contract;
- a corrupt record must not silently disappear while later records are returned as if the history were complete;
- repeated queries over an unchanged store must return equivalent results;
- concurrent append/query behavior must be defined (snapshot, prefix, or another explicit consistency model);
- query must not mutate the store or weaken its permissions.

Tests must include boundary timestamps, duplicate timestamps, out-of-order wall-clock values, empty result ranges, very large histories, limit truncation, and malformed records before/within/after the requested range. A query must not hide corruption merely because the corrupt record falls outside the requested time range if doing so would falsely imply a complete trustworthy history.

## 7. Export contract

Export is a security-sensitive data-release operation, not just a string conversion.

The suite must verify:

- export includes exactly the records in the requested range under the documented boundary semantics;
- output is deterministic, versioned, unambiguous, and safely parseable;
- encoding and escaping round-trip all permitted field contents;
- secrets and configuration values never appear;
- corruption or integrity failure produces a clear failure and does not return a misleading partial export;
- large exports obey bounded-memory or documented size limits;
- output is not partially replaced on failure when exporting to a file;
- export authorization is enforced by the owning service boundary (the store itself must not be mistaken for an authorization system);
- audit records for export operations do not recursively leak exported content.

Tests must distinguish an internal serialization API from an externally downloadable/exported artifact. If the service authorizes export, an integration test must prove that denied principals cannot obtain the artifact and that allowed exports are themselves audited.

## 8. Retention and pruning contract

Retention must preserve the evidence that policy says must remain available. It must not create a window in which the old log is deleted before a replacement is safely committed.

The target behavior must include:

- explicit retention policy and cutoff semantics;
- atomic publication of the retained history;
- unique temporary files created securely in the same protected directory;
- flush of the replacement file before publication and directory metadata durability where supported;
- safe replacement semantics without a delete-then-rename data-loss window;
- cleanup of temporary artifacts after success and failure;
- preservation of the original audit history if replacement cannot be completed;
- concurrency coordination with append/query and other prune operations;
- behavior for cutoff before all events, after all events, equal timestamps, empty history, and invalid cutoff;
- prevention of symlink/reparse-point substitution for temporary and destination paths;
- explicit handling of retention policy failure (fail closed where required; never silently claim records were pruned).

Failure injection must cover failure while reading, writing the temporary file, flushing it, validating it, replacing the original, and syncing the containing directory. After each injected failure, reopening the store must show either the complete old history or the complete new retained history—never an undocumented mixture or an empty replacement caused by a failed fallback.

Retention must not remove records still required by legal, compliance, incident-response, or product policy. If immutable/WORM archival is required by deployment policy, local pruning must not bypass that external retention boundary.

## 9. Filesystem and platform security

The file-backed store must treat the audit path and its parent directory as hostile inputs unless established by a trusted bootstrap.

Tests must cover:

- relative, empty, malformed, and traversal paths;
- symlink/reparse-point parent and target paths;
- target being a directory, device, FIFO, or other non-regular object;
- pre-created files owned by another identity;
- permissive or changed permissions/ACLs;
- replacement of a path component between validation and open (TOCTOU);
- hard-link and alias cases where supported by the threat model;
- concurrent creation of the same file;
- file replacement while the store is open;
- cleanup and temporary-file safety.

On POSIX/Android, tests should verify descriptor-relative operations, no-follow behavior, regular-file identity, effective owner, restrictive mode, and correct handling of interrupted system calls. On Windows, tests must verify handle-based inspection, reparse-point rejection, owner-only DACL behavior, sharing semantics, and race-resistant open/replace behavior. A path-based pre-check followed by a separate open is not sufficient evidence of race resistance.

The suite must be platform-aware: unsupported guarantees must be reported as unsupported, not silently skipped and counted as passed. Platform-specific tests must run on the platform whose operating-system behavior they claim to validate.

## 10. Concurrency and process-restart behavior

The store must define its concurrency model. At minimum, tests must cover multiple threads appending distinct event identities, readers observing appends, query racing with retention, two retention attempts, and close/reopen while other operations are coordinated.

If multiple processes are supported, use separate processes—not merely threads—to verify:

- no interleaved or duplicated records;
- correct lock acquisition/release after process termination;
- safe recovery after a writer exits during append;
- no stale lock that permanently blocks recovery;
- no reader accepts an incomplete final record as complete evidence;
- append ordering and sequence continuity across restarts.

Stress tests must use reproducible seeds, bounded duration, and post-run verification of every accepted record. A stress test that only checks process exit status is insufficient.

## 11. Corruption and crash recovery

The suite must construct controlled corruptions and interrupted states, including:

- truncated final record at every byte boundary for a representative record;
- truncated middle record;
- invalid field encoding;
- invalid numeric fields and enum values;
- missing or extra fields;
- malformed record version;
- duplicated, missing, or reordered sequence numbers;
- authentication/checksum mismatch;
- interrupted retention publication;
- stale temporary files from prior crashes.

The store must define whether it rejects the entire history, exposes only a verified prefix with an explicit incomplete status, or uses a documented recovery protocol. It must never silently discard damaged evidence and return the remaining records as a complete audit trail.

Recovery must be idempotent: repeating recovery must not duplicate, reorder, or further destroy records. Tests must reopen the store after simulated crashes and verify the exact recovered state.

## 12. Error contract and observability

Errors must be stable enough for callers and tests to classify without parsing operating-system prose. They must distinguish invalid input, access denial, corrupt record, integrity failure, unavailable storage, durability failure, concurrency conflict, and retention publication failure.

Diagnostics may include a safe operation identifier and correlation identifier, but never event payloads, secret values, raw key material, or untrusted file bytes. Error-path tests must scan returned messages and captured diagnostics for sentinel secrets and attacker-controlled strings.

The store must not convert a failed operation into an empty successful result. In particular, query failure and a genuinely empty audit history must remain distinguishable.

## 13. Service-level security integration

The audit store alone cannot prove that every Configuration operation is audited. The suite must therefore include focused integration coverage—or coordinate with `ConfigurationAuthorizationAuditTests.cpp`—for these invariants:

1. A denied security-sensitive operation is recorded with a denied result and no value payload.
2. A required pre-commit/allowed audit append failure prevents the protected state change.
3. A successful state change is correlated with the correct revision and completion event.
4. A failure after an allowed record is durable is represented honestly; the system must not rewrite history to imply that the state change succeeded.
5. A secret read is audited before the secret is revealed when that is the security contract.
6. An audit-store outage in production mode follows the declared fail-closed policy.
7. Principal, organization, tenant, action, resource, and correlation identity are sourced from trusted service context, not accepted as arbitrary client claims.
8. No audit event contains the old/new setting value or secret plaintext.

The suite must not duplicate every RBAC matrix case if that is owned by the authorization suite. Its integration assertions should focus on the persistence boundary and the consequences of audit failure.

## 14. Test architecture and quality requirements

The test source should be organized into named test cases or clearly separated test sections. Each case must state the invariant it protects and must fail with a diagnostic that identifies the violated contract.

Requirements:

- use unique per-test temporary directories; never share a fixed global temporary filename across parallel test processes;
- use RAII cleanup that preserves artifacts when a test fails if they are needed for diagnosis;
- avoid relying solely on `assert` if the build can define `NDEBUG`; ensure test assertions remain active in every supported configuration;
- do not use sleeps as synchronization; use barriers, latches, pipes, events, or deterministic fault-injection points;
- do not make tests depend on wall-clock timing except when the clock itself is under test;
- use an injectable clock for timestamp boundary and clock rollback scenarios;
- use deterministic random data and report the seed;
- isolate fault injection behind test seams that do not weaken production behavior;
- test the public interface and the real file implementation;
- verify raw persisted bytes as well as parsed query results;
- clean up all temporary files and handles even when a test fails;
- keep platform-specific assertions explicit and correctly gated;
- classify every new test in `Tests/TEST_MATRIX.md` and register active executables in `Tests/CMakeLists.txt`.

The suite must be repeatable under parallel CTest execution and on clean machines. A test that passes only because a prior run left a directory, file, key, or permission state behind is invalid.

## 15. Required test groups and acceptance matrix

| Group | Required proof | Minimum failure cases |
|---|---|---|
| Event validation | Invalid or oversized events never enter the log | Missing identity, invalid enum, delimiter injection, invalid encoding, size overflow |
| Privacy | No values or secrets are persisted or exported | Sentinel secret in every field/error/export path |
| Append durability | Success means a complete durable record | Short write, disk full, flush failure, interrupted write |
| Framing and parsing | Records are unambiguous and versioned | Truncation, extra/missing fields, invalid encoding |
| Query | Range, order, limit, and errors are deterministic | Boundary timestamps, duplicate timestamps, corruption, limit edge cases |
| Export | Exact, safe, complete export | Export failure, corruption, escaping, oversized history |
| Retention | Atomic pruning without evidence loss | Temp write/flush/replace/sync failure, concurrent append |
| Filesystem | Protected regular file under trusted private directory | Symlink/reparse, traversal, wrong owner, permissive ACL/mode, TOCTOU |
| Integrity | Unauthorized modification is detected | Bit flip, deletion, insertion, reorder, rollback, wrong key |
| Concurrency | No torn/interleaved/duplicated records | Parallel threads/processes, reader/pruner races |
| Recovery | Restart never silently blesses incomplete history | Crash during append/prune, stale temp, partial tail |
| Service integration | Required audit failure blocks protected operation | Audit unavailable, denied action, post-commit failure |
| Diagnostics | Errors are classifiable and non-sensitive | OS error echo, malformed input echo, secret sentinel |

A group is complete only when its tests execute against the production implementation and all applicable platform configurations. A source file existing, a CMake target being declared, or a test passing on one operating system does not establish cross-platform correctness.

## 16. Relationship to neighboring module contracts

- `ConfigurationAudit.hpp` defines the public event/store abstraction. Tests must verify behavior through that abstraction and must not assume private implementation details except in explicitly identified platform-security tests.
- `src/Audit/ConfigurationAudit.cpp` is the file-backed implementation and must satisfy append, query, export, retention, path, and recovery guarantees.
- `PlatformPaths` supplies private-directory preparation. Audit-specific tests must still validate the final audit file itself; a private parent directory does not by itself prove the file is safe.
- `ConfigurationAuthorizationAuditTests.cpp` owns the broader authorization matrix and service-level policy behavior. This suite owns the correctness and failure semantics of audit persistence.
- `ConfigurationAuthenticatorTests.cpp` owns the shared authenticator contract. If the audit log adopts authenticated records or chaining, its own integration tests must prove that the audit store actually uses the authenticator and rejects invalid history.
- `Tests/TEST_MATRIX.md` is the authoritative inventory. The audit-store suite is active only when its executable is built and registered by the module test configuration.

## 17. Current source observation — not a completion claim

At the time this document was prepared from the repository's `main` branch, the referenced test source exercised a compact happy path: creation of a private temporary directory, appending two events, querying them, exporting a time range, pruning an older event, and querying the retained event.

The inspected file-backed implementation uses a tab-separated record with hexadecimal encoding for string fields, appends and flushes the file, and implements retention by writing a fixed-suffix temporary file before attempting replacement. The public store interface exposes append/query/prune/export and a durability capability flag.

Those observations describe only the inspected source, not proof of production security. The desired contract above is intentionally stronger. In particular, the current happy-path test does not by itself prove concurrent/process safety, crash consistency, atomic retention, tamper evidence, full event validation, complete privacy under all error paths, or resistance to filesystem races. The platform implementation and these guarantees require dedicated executable tests and implementation work before they may be claimed.

## 18. Acceptance criteria

This test suite is acceptable as production security evidence only when all of the following are true:

1. Every applicable requirement in Sections 3–13 maps to one or more executable tests or is explicitly documented as not supported by the product threat model.
2. Tests use the real file-backed audit store and real platform filesystem behavior for platform claims.
3. Failure injection demonstrates the required fail-closed and no-data-loss behavior.
4. Raw file bytes, query results, exports, and errors are checked for sensitive-data leakage.
5. Concurrency and restart tests verify record integrity and ordering, not merely absence of crashes.
6. Retention cannot destroy the previous valid history on a failed replacement.
7. Corrupt or unauthenticated history is never silently presented as complete trusted evidence.
8. All tests are deterministic, isolated, parallel-safe, and active in Release as well as Debug configurations.
9. The CMake test registration and `Tests/TEST_MATRIX.md` classification agree.
10. Results are reported per platform and per executed test. Untested platforms and unexecuted crash/device scenarios remain explicitly unverified.

**Final rule:** the audit trail must be trustworthy precisely when the system is under failure or attack. The test suite must therefore prioritize hostile inputs, interrupted I/O, concurrent access, recovery, retention, and privacy—not only the successful append/query path.
