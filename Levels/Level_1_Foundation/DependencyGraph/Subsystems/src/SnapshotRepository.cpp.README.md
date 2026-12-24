# SnapshotRepository.cpp — Normative Persistence Contract and Implementation Blueprint

> **Document type:** normative engineering specification for the implementation in this translation unit.  
> **Status:** target-state contract, not an implementation or verification report.  
> **Scope:** `src/SnapshotRepository.cpp`, its public contract in `SnapshotRepository.hpp`, and the persistence invariants required by DependencyGraph.  
> **Rule:** describe the system that must exist. Do not interpret this document as evidence that any requirement is already implemented.

## 1. Purpose and architectural position

`SnapshotRepository` is the durable-history boundary for immutable DependencyGraph snapshots. It converts an already validated, committed `SnapshotPtr` into a versioned persistent representation and restores that representation as a new immutable snapshot.

It is not the live graph, transaction coordinator, dependency resolver, audit authority, event dispatcher, or source-of-truth for domain entities. The live graph remains owned by `SnapshotStore`; graph construction and normalization remain owned by ingestion and domain adapters; graph identity remains defined by the snapshot model and `GraphFingerprint`.

The repository must provide a precise answer to four questions:

1. Was this exact snapshot accepted by the repository?
2. Can the accepted snapshot be recovered after process termination or machine restart, to the durability level explicitly promised by the selected backend?
3. Is the recovered content structurally valid, compatible, and identical to the content that was committed?
4. Can retention, concurrent writers, corruption, migration, and recovery occur without silently destroying the last known-good history?

A file merely appearing in the directory is not proof of a successful save. A successful stream flush is not, by itself, proof of power-loss durability.

## 2. Ownership boundaries and dependencies

### 2.1 Inputs and collaborators

- **`SnapshotPtr`:** immutable input; repository never mutates it or retains a mutable alias.
- **`Snapshot` / graph model:** authoritative data model for identity, revision, context, nodes, edges, constraints, and provenance.
- **`GraphFingerprint`:** canonical content identity/integrity input. Its canonicalization rules and algorithm version must be explicit and stable.
- **`snapshot_repository_detail`:** private serialization primitives and format codecs. These helpers must not become a second public graph model.
- **Filesystem abstraction / platform adapter:** owns atomic replacement, durable flush, directory synchronization, locking, and platform-specific error translation.
- **Retention policy:** controls eligible history removal; it must never override pins, leases, or recovery safety rules.

### 2.2 Explicit non-responsibilities

The repository must not:
- create, mutate, validate business semantics for, or publish a live graph snapshot;
- run dependency analysis, cycle detection, planning, or resolution;
- infer graph changes from filesystem state;
- dispatch graph events or use callbacks as the persistence transaction;
- replace `GraphAuditTrail` or claim that a plain history text file is a tamper-proof audit log;
- execute data, plugin code, paths, or commands recovered from a snapshot;
- silently change schema, policy, or graph semantics during load;
- claim multi-process safety, crash consistency, or exactly-once semantics unless the selected implementation and tests establish them.

### 2.3 Dependency direction

The dependency direction is one-way:

`SnapshotStore / committed Snapshot -> SnapshotRepository -> versioned storage`

The repository may depend on graph model and fingerprint contracts. Graph model code must not depend on repository implementation details. Higher levels may consume the public repository contract but must not introduce an alternate snapshot persistence owner.

## 3. Required public contract

Keep the public API narrow and value-oriented. The current conceptual operations are:

- `Save(const SnapshotPtr&)`
- `Load(const std::string& id) const`
- `List() const`
- `Prune()`

The public types should expose stable metadata and policy, not file handles, temporary names, lock objects, or codec internals.

### 3.1 Construction and configuration

Construction/configuration must validate:
- non-empty, supported schema and policy identifiers;
- a normalized repository root and explicit symlink policy;
- retention bounds and protected-history rules;
- maximum snapshot bytes, node/edge/constraint counts, string sizes, and aggregate decoded memory;
- durability mode and concurrency mode;
- supported storage-format versions and migration policy.

Invalid configuration must fail explicitly before any destructive filesystem action. Creating a repository must never implicitly clear an existing directory. The caller must be able to distinguish a new repository, a compatible repository, a repository requiring recovery, and an incompatible repository.

If construction cannot return a structured error, provide an explicit `Open`/initialization operation or a queryable initialization result. Do not defer fatal configuration errors until an unrelated Save call.

### 3.2 SnapshotMetadata

Metadata returned by `List` must be sufficient for history browsing without decoding every full graph where an authenticated index is available. At minimum it identifies:
- snapshot ID and graph revision;
- canonical graph fingerprint;
- schema version, policy version, and storage-format version;
- creation time in a defined UTC representation;
- file size and node/edge counts;
- verification state and migration state, where applicable.

An index is a cache, not an independent authority. On mismatch, the implementation must verify the underlying record and either rebuild the index safely or report a consistency error. It must not return metadata that claims a fingerprint or revision contradicted by the snapshot payload.

### 3.3 Retention policy

Retention must be explicit and inspectable. It should support:
- maximum snapshot count and/or maximum retained bytes;
- age-based retention where required;
- pinned snapshots and externally held leases/references;
- preservation of the newest known-good snapshot;
- optional protected revisions or named checkpoints;
- deterministic victim selection;
- a declared behavior when deletion fails or storage is full.

A zero limit must have one documented meaning. The recommended safe meaning is **disable automatic deletion**, not delete everything. Retention is never allowed to remove a snapshot that is pinned, leased, needed by an incomplete recovery transaction, or the only recoverable state.

## 4. Identity, immutability, and idempotency

A snapshot ID is a repository key, not a path supplied by an untrusted caller. Validate it against a strict allow-list before deriving any path. Reject separators, dot segments, control characters, alternate-stream syntax, reserved platform names where relevant, and overlong identifiers.

The repository must enforce these rules:

1. A committed snapshot is immutable.
2. An existing ID with the same revision and fingerprint is an idempotent duplicate only if the repository can prove the stored record is the same logical snapshot.
3. An existing ID with different content is a conflict; never overwrite it silently.
4. The repository must not assume that ID uniqueness is guaranteed by random generation alone.
5. The stored ID, filename key, revision, and fingerprint must agree during Load and List.
6. A failed Save must leave the prior committed history unchanged and must not leave a partial record visible as committed.

If a caller retries after an ambiguous I/O failure, the result must be resolvable by reading the commit record/index and comparing identity, rather than blindly writing a second logical entry.

## 5. Canonical snapshot format

Use a binary, self-describing, explicitly versioned format. The record must contain:
- fixed magic bytes;
- storage-format version;
- schema version and policy version;
- snapshot ID and graph revision;
- complete graph context;
- nodes, including stable IDs, kind, label, version, provenance, properties, and constraints;
- edges, including ID, endpoints, type, provenance, reason, properties, and constraints;
- canonical graph fingerprint;
- optional checksum/authentication envelope and creation metadata.

### 5.1 Deterministic encoding

For the same logical snapshot and the same format version, encoding must be byte-for-byte deterministic. This requires:
- fixed byte order and integer widths;
- explicit length-prefix rules;
- stable ordering of maps, sets, nodes, edges, and other collections;
- explicit enum numeric assignments, never relying on accidental declaration order;
- defined text encoding and normalization policy;
- no pointer values, process-local addresses, locale-dependent formatting, or uninitialized padding;
- stable timestamp representation or exclusion of nondeterministic timestamps from graph identity.

Changing a field layout, enum meaning, canonicalization rule, or fingerprint algorithm requires a format/schema/algorithm version change and a migration or rejection policy.

### 5.2 Decoder hardening

The decoder must reject before allocation or iteration:
- unsupported magic/version;
- truncated headers or payloads;
- lengths/counts above configured limits;
- integer overflow in length multiplication, offsets, or aggregate-size calculations;
- duplicate map keys, set entries, node IDs, or edge IDs;
- invalid enum values;
- malformed identifiers, invalid provenance, invalid constraints, and dangling graph references;
- invalid graph context;
- mismatched filename and embedded ID;
- unsupported schema/policy combinations;
- fingerprint mismatch;
- unexpected trailing bytes.

The decoder must enforce a total file-size ceiling and an aggregate decoded-memory budget, not merely per-string and per-collection limits. A file with a million individually legal fields can still exceed the permitted total resource budget.

The parser must be exception-safe. Allocation failure, stream failure, and malformed input must become structured errors; partially decoded objects must be discarded without changing repository state.

### 5.3 Integrity is not authenticity

A cryptographic or non-cryptographic fingerprint can detect accidental or deliberate content changes only to the extent guaranteed by its algorithm and trust model. If hostile local modification is in scope, use an authenticated integrity mechanism with protected keys or a trusted external signature. Do not call a plain hash, filename, or writable history log tamper-proof.

## 6. Save protocol: transaction and commit point

Save must implement a documented state machine. A recommended protocol is:

1. **Validate input:** reject null pointer, invalid snapshot identity, invalid graph state, unsupported versions, and resource-limit violations.
2. **Canonicalize:** compute the canonical fingerprint and deterministic encoded representation from the immutable snapshot.
3. **Acquire coordination:** acquire the repository's writer coordination (process-local and, when promised, cross-process). Define lock ordering and bounded wait behavior.
4. **Resolve duplicate/conflict:** inspect the committed index/record for the ID. Return idempotent success only for a verified identical record; otherwise return conflict.
5. **Create unique staging record:** create a collision-resistant temporary file exclusively in the destination filesystem and under the repository root. Do not use a predictable shared temporary name.
6. **Write completely:** handle short writes, stream errors, and interrupted system calls. Do not assume one write persists all bytes.
7. **Flush and validate staging:** flush userspace buffers, request the configured OS-level durable flush, close successfully, then decode/verify the staged record (or use an equally strong validation path).
8. **Publish atomically:** atomically publish the immutable snapshot record without replacing a different existing record. Atomicity guarantees must be documented per supported filesystem/platform.
9. **Commit metadata:** update a journal/index using a recoverable protocol. The committed marker must only become visible after the snapshot record is durable to the promised level.
10. **Durability barrier:** sync the containing directory or use the platform equivalent where the durability mode promises survival of power loss.
11. **Release coordination:** release locks and return success only after the defined commit point.

### 6.1 Commit-point semantics

Document separate guarantees:
- **Process-crash consistency:** after process termination, recovery yields either the prior committed state or the new committed state, never a partial committed record.
- **OS-crash consistency:** after kernel/OS crash, committed records remain recoverable according to filesystem guarantees.
- **Power-loss durability:** acknowledged commits survive sudden power loss, requiring file and directory durability operations supported by the platform/filesystem.

If a platform cannot provide a guarantee, return or expose the weaker durability mode. Do not silently label `ofstream::flush` as durable-to-disk.

### 6.2 History/index ordering

A snapshot payload and its history/index record form one logical commit. Use a journal, manifest generation, or another recoverable protocol that can distinguish:
- staged but uncommitted files;
- published payloads awaiting metadata commit;
- fully committed records;
- tombstones/deletions awaiting completion.

A metadata append failure after payload publication must not trigger an unsafe deletion of a payload that may already be visible or durable. Recovery must deterministically finish or roll back the incomplete transaction. Never report a generic failure while leaving the caller unable to determine whether the ID committed.

## 7. Load protocol

Load must:
1. validate the snapshot ID before constructing a path;
2. resolve the record beneath the canonical repository root without escaping it;
3. enforce the symlink/reparse-point policy and defend against path substitution/TOCTOU;
4. open the record in a way consistent with the selected sharing/locking policy;
5. check file type and total size before decoding;
6. decode with strict bounds and exact format-version handling;
7. validate the full graph model, including references and constraints;
8. compare embedded ID, requested ID, filename identity, schema, policy, and format versions;
9. recompute and compare the canonical fingerprint;
10. return a new immutable `SnapshotPtr` only after all checks succeed.

No partially decoded snapshot may escape. Load must not silently migrate and overwrite the source record. If migration is supported, use an explicit migration operation or a read-only migration view followed by a separate verified commit.

Missing, corrupt, incompatible, unauthorized, and I/O-failed records must produce distinguishable structured error categories. Diagnostics should include the record identity and failure stage without leaking sensitive graph properties.

## 8. List and index consistency

List must return deterministic ordering with a documented comparator, for example revision ascending followed by snapshot ID. If two snapshots share a revision, ID is the stable tie-breaker. Do not depend on filesystem directory iteration order.

List must define whether it:
- verifies every payload on each call;
- reads a verified manifest/index and performs lazy verification;
- offers separate fast metadata listing and full verification operations.

The choice must be explicit. A fast listing must not claim every payload was freshly verified. A full verification must report corruption precisely and must not silently skip invalid records.

Directory enumeration errors, inaccessible entries, malformed filenames, duplicate identities, stale index rows, and unexpected files need explicit handling. Temporary/staging files must never appear as committed snapshots.

## 9. Prune and deletion protocol

Prune is a transactional maintenance operation, not a best-effort loop over files.

Required behavior:
- compute eligible victims from verified metadata;
- sort victims deterministically;
- exclude pinned/leased snapshots and incomplete-transaction dependencies;
- preserve the newest known-good snapshot and configured checkpoints;
- record deletion intent/tombstone before irreversible deletion when a journal is used;
- delete only records owned by the repository;
- synchronize metadata and directory state to the promised durability level;
- recover safely if interrupted between tombstone, file deletion, and index compaction;
- report every failure and any partial progress in a structured result.

Prune must not delete the oldest records until it has verified that the retention calculation itself is based on a consistent committed set. If one candidate is corrupt, policy must state whether to stop, quarantine it, or continue; silently treating corruption as a valid old snapshot is unacceptable.

A successful Save followed by a failed Prune should have unambiguous semantics: the new snapshot remains committed and loadable, while the maintenance failure is separately reported. Prune failure must never roll back or delete the newly committed snapshot.

## 10. Concurrency and filesystem safety

Define the supported concurrency model:
- multiple readers in one process;
- multiple writers in one process;
- multiple processes sharing one repository;
- external backup/indexing tools observing the directory.

At minimum, concurrent writers must not publish the same ID twice, lose history entries, race retention against Load, or prune a record while it is being read under a promised lease model.

Use exclusive creation for staging files and a documented lock or compare-and-swap protocol for commit metadata. Atomic rename alone does not serialize two writers or protect a separate history log. Lock files must have stale-owner recovery rules and must not be mistaken for proof that an owner is alive.

Do not hold a global repository lock during expensive graph analysis or arbitrary callbacks. Restrict critical sections to filesystem state transitions and index/journal updates. Define lock order to avoid deadlocks.

Use canonical root validation, no-follow/open-relative filesystem APIs where available, and explicit symlink/reparse-point handling. A path string check alone does not prevent a time-of-check/time-of-use race.

## 11. Recovery and repository health

Provide an explicit, repeatable recovery procedure invoked at repository open or through a maintenance API. It must:
- scan journal/manifest generations and staging artifacts;
- classify each record as committed, incomplete, orphaned, corrupt, incompatible, or quarantined;
- validate candidates before making them visible;
- complete or roll back interrupted commits deterministically;
- rebuild a stale index from verified committed records where safe;
- never infer commitment from file existence alone;
- preserve the last known-good snapshot;
- retain diagnostic evidence for quarantined/corrupt records;
- be idempotent: running recovery repeatedly produces the same healthy state.

Recovery must not delete unknown files or rewrite legacy data without an explicit policy. It must expose a health report with counts and actionable error details.

## 12. Schema, policy, and format migration

Keep these versions distinct:
- **storage format version:** binary layout and codec;
- **graph schema version:** meaning and structure of graph data;
- **policy version:** interpretation/compatibility rules;
- **fingerprint algorithm version:** canonical identity algorithm.

A version mismatch must never be treated as success by comparing only strings or skipping validation. Maintain explicit migration functions with:
- source and destination versions;
- deterministic transformation rules;
- validation before and after migration;
- preservation of source data until the migrated record is committed;
- migration provenance and test fixtures;
- rollback/recovery behavior if migration is interrupted.

Unknown future versions must be rejected safely. Backward compatibility must be intentional, tested, and bounded. A legacy format may be read only if its exact semantics are understood; do not guess missing fields.

## 13. Error model and observability

Use structured errors for at least:
- invalid argument/identity/configuration;
- not found;
- already exists / identity conflict;
- corrupt or truncated record;
- unsupported format/schema/policy;
- fingerprint/integrity failure;
- permission denied;
- resource limit exceeded;
- lock timeout / concurrency conflict;
- filesystem read/write/flush/rename/sync/delete failure;
- recovery required or recovery failed.

Include operation stage, snapshot ID, relevant revision, and OS error code where available. Avoid flattening all failures into `InvalidState` with only a message string.

Expose metrics for save/load/list/prune/recovery counts, bytes, durations, failures by stage, lock wait, corrupt records, migrations, and retained bytes. Metrics must not change persistence behavior and must not leak graph contents.

## 14. Security and privacy

Treat repository files as untrusted input, even when they reside under the configured root. Enforce:
- path traversal and symlink/reparse-point defenses;
- strict size/count/enum/identity validation before allocation;
- integrity/authenticity checks according to the threat model;
- permission separation for read, export, write, prune, and recovery;
- no execution of stored content;
- no secret-bearing properties in diagnostics, filenames, or unauthenticated metadata;
- bounded CPU and memory during decode and verification;
- explicit retention/deletion behavior for sensitive source metadata.

A snapshot fingerprint is not an authorization decision. Trust and provenance must be validated through the graph's trust contract and the caller's access policy.

## 15. Performance and operational behavior

Optimize only after preserving correctness:
- avoid holding writer locks while computing the graph fingerprint or encoding immutable input;
- stream large payloads when necessary while maintaining a bounded memory budget;
- avoid decoding every full graph for routine metadata listing if a verified index can satisfy the contract;
- batch index compaction and retention safely;
- measure bytes written/read, serialization throughput, decode throughput, lock contention, and prune cost;
- document expected filesystem and repository-size limits.

Benchmarks must distinguish cold/warm cache, payload size, graph shape, and storage medium. Performance numbers must not be presented as correctness tests.

## 16. Required test strategy

Tests must exercise the actual production codec and filesystem protocol, not a parallel fake implementation. Use isolated temporary roots and deterministic fixtures. Every test must clean up safely even after assertion or exception.

### 16.1 Unit and format tests
- round-trip empty/minimal/large valid snapshots;
- exact preservation of ID, revision, context, nodes, edges, constraints, provenance, and fingerprint;
- deterministic bytes for logically identical snapshots created in different insertion orders;
- every supported format version and explicit rejection of unknown versions;
- invalid IDs, invalid enums, duplicate IDs/keys, dangling references, invalid constraints;
- truncated header/payload at every field boundary and trailing bytes;
- per-field and aggregate size/count limits, integer overflow, and allocation failure;
- fingerprint mismatch and metadata/payload disagreement.

### 16.2 Save/Load integration
- save then load and compare complete graph semantics and fingerprint;
- duplicate identical save is idempotent according to the declared contract;
- same ID with different content is rejected without modifying the original;
- schema/policy/format incompatibility is explicit;
- List returns deterministic metadata and never lists staging files;
- Save/Load behavior is correct across repository reopen.

### 16.3 Concurrency
- many writers saving distinct IDs without lost index/history entries;
- many writers racing the same ID;
- same-process and multi-process writers if multi-process support is claimed;
- List/Load racing Save and Prune;
- readers holding leases while Prune runs;
- lock timeout, stale lock recovery, and process termination while holding coordination.

### 16.4 Failure recovery / fault injection
Inject failure at every transition:
- before staging creation;
- partial payload write;
- flush and close;
- staging verification;
- atomic publish;
- journal/manifest append or generation swap;
- file and directory sync;
- after payload publish but before commit marker;
- tombstone write and record deletion;
- index compaction;
- recovery itself.

For each crash window, restart/reopen and prove the repository returns either the old committed state or the new committed state according to the commit point, with no false success, silent loss, or visible partial record. Repeat recovery to prove idempotency.

### 16.5 Security and stress
- traversal, absolute paths, alternate data streams, symlink swaps, and reparse points;
- maliciously large length/count fields and decompression/CPU exhaustion if compression is ever added;
- fuzz the decoder and assert bounded resource use;
- large graph save/load/list/prune stress;
- disk full, permission changes, read-only directory, and transient I/O failures;
- corruption of payload, manifest, journal, and index independently.

### 16.6 Acceptance evidence
A test is verified only when the real test executable ran and its exit status and environment were recorded. A CMake target or test source file is not proof of execution. Record exact configure/build/test commands, platform, compiler, and result. Do not run or dispatch repository GitHub Actions automatically as part of a documentation commit.

## 17. Current repository observations (baseline only; not the target contract)

The following observations were made from the current `main` versions of the named files. They explain why the target contract above is intentionally stronger; they are not a substitute for a full implementation audit.

- `SnapshotRepository.cpp` currently performs directory creation, a pre-existence check, a uniquely named temporary write, stream flush, rename, a text `history.log` append, and count-based pruning.
- The current stream flush does not establish an OS-level durable flush or directory synchronization. Therefore power-loss durability must not be claimed from this sequence alone.
- The existence check and later rename are not a complete cross-process uniqueness protocol. Two writers can race unless a separate coordination mechanism is added.
- If history append fails after rename, the current path removes the destination. A crash or ambiguous filesystem result around that boundary can leave the file and history in different states; a recoverable commit protocol is required instead of destructive cleanup.
- `List` currently decodes each `.gpg` record and verifies its fingerprint, but it does not enforce the repository instance's schema/policy compatibility in the same way as `Load`.
- `Prune` currently selects by revision/ID and removes files directly. It has no pin/lease model, transactional tombstones, or crash-recovery protocol.
- The codec helpers and binary format currently live inline in `SnapshotRepository.hpp`; the implementation must preserve a single codec authority and keep the public-header dependency cost under review.
- The current focused test covers a round trip, fingerprint equality, count retention, policy mismatch on Load, tampering, and traversal rejection. It does not establish concurrent-writer safety, power-loss durability, crash recovery, migration, pin/lease behavior, or adversarial decoder resource bounds.

These are source observations, not test results. They must be rechecked whenever the implementation changes.

## 18. Implementation roadmap and definition of done

Implement in dependency order:

1. **Contract and validation:** configuration, identity, resource limits, structured errors, deterministic codec, strict decoder.
2. **Integrity:** canonical fingerprint verification, exact version handling, corruption classification, format fixtures.
3. **Safe single-process commit:** unique exclusive staging, staged verification, atomic publication, idempotency/conflict behavior.
4. **Recoverable metadata:** journal/manifest protocol, explicit commit point, startup recovery, index rebuild.
5. **Durability adapters:** platform-specific file and directory sync with accurately named durability levels.
6. **Concurrency:** writer coordination, multi-process guarantees if required, Load/Prune lease coordination.
7. **Retention:** pins, leases, deterministic victim selection, tombstones, recoverable deletion.
8. **Migration and operations:** versioned migrations, health report, metrics, operational documentation.
9. **Verification:** unit, integration, concurrency, failure-injection, security, fuzz, and stress evidence.

The file is complete only when:
- its behavior matches this contract or any explicitly documented, narrower guarantee;
- no failure path can silently destroy a previously committed snapshot;
- every returned success has a precise and testable commit meaning;
- all supported format versions have fixtures and compatibility tests;
- recovery is deterministic and idempotent;
- concurrency and retention guarantees are proven at the level claimed;
- CMake builds and links the implementation and focused tests correctly;
- documentation distinguishes implemented, partial, planned, and verified behavior.

## 19. Related source-of-truth files

Review these contracts together when changing this implementation:

- `include/GPlatform/DependencyGraph/SnapshotRepository.hpp` — public API, metadata/policy types, codec boundary.
- `include/GPlatform/DependencyGraph/Graph.hpp` — graph model, validation, immutable snapshot and result contracts.
- `include/GPlatform/DependencyGraph/GraphFingerprint.hpp` — canonical content identity.
- `include/GPlatform/DependencyGraph/GraphSnapshotStore.hpp` and its model definitions — live snapshot ownership and publication boundary.
- `src/GraphAudit.cpp` / `GraphAudit.hpp` — audit responsibility and its distinct guarantees.
- `src/GraphEvents.cpp` / `GraphEvents.hpp` — post-publication notification semantics.
- `tests/SnapshotRepositoryTests.cpp` — focused persistence contract tests.
- `Subsystems/CMakeLists.txt` — library source registration, test target registration, install/export behavior.
- `DependencyGraph/README.md` and `Subsystems/README.md` — system-level architecture and dependency direction.

**Final invariant:** SnapshotRepository is a durable, versioned, verifiable history boundary for immutable committed graph snapshots. It must never confuse a written file with a committed snapshot, a hash with authorization, a flush with power-loss durability, directory enumeration with a consistent index, or best-effort deletion with transactional retention.
