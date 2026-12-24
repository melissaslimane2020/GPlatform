# ConfigurationAudit.hpp — Normative API and Engineering Contract

## 1. Purpose and status of this document

This document defines the **required product contract** for
`GPlatform/Configuration/ConfigurationAudit.hpp`. It describes the behavior,
guarantees, boundaries, and integration expected from a production-grade
configuration audit subsystem. It is a target-state specification, not a claim
that every requirement is currently implemented or verified.

The header is the public C++ contract for recording and reading security- and
governance-relevant activity in the Configuration foundation module. It must
remain a small, platform-neutral interface. Platform-specific file handling,
cryptography, operating-system identity, locking, and durability mechanisms
belong behind implementation boundaries.

The audit subsystem is not an ordinary debug logger. It is a security record
of decisions and state-changing operations. Its records must be suitable for
incident investigation, compliance review, operational diagnosis, and
reconstruction of the sequence of configuration changes, without disclosing
configuration values or secrets.

## 2. Architectural position and ownership

ConfigurationAudit belongs to **Level 1 — Foundation / Configuration**.
It is a foundational service used by the Configuration service and its
security-sensitive workflows. Higher-level systems may consume the
Configuration service, but must not create competing audit histories for
configuration authorization or persistence decisions.

The dependency direction is:

- Configuration service and security workflows produce audit facts.
- The audit contract defines the portable event and store abstraction.
- A concrete store implements persistence, integrity, retention, query, and
  export guarantees.
- Platform facilities provide private storage, durable flush, cryptographic
  primitives, and process-safe synchronization where required.
- Authorized administrative and diagnostic surfaces query or export records
  through policy-controlled service APIs.

The public header must not depend on Windows, Android, POSIX, a database
vendor, a logging framework, a UI toolkit, or a concrete file format. It must
not own global mutable state, start background threads, or perform I/O merely
because it is included.

There must be one authoritative audit path for Configuration operations.
Adapters may forward audit requests, but must not silently bypass the
Configuration service's policy and audit controls.

## 3. Responsibilities

The contract must support the following responsibilities:

1. Record authorization decisions, including allowed and denied requests.
2. Record operation outcomes, distinguishing successful completion from
   failure.
3. Attribute each event to a trusted principal and the applicable
   organization, tenant, and execution context.
4. Identify the action and target resource using stable, bounded identifiers.
5. Correlate events belonging to one request or distributed operation.
6. Bind state-changing events to the configuration revision they observed or
   produced.
7. Persist accepted events with explicitly stated durability guarantees.
8. Query records over a bounded time interval with deterministic ordering and
   bounded resource use.
9. Export a well-defined, machine-readable representation without leaking
   configuration values or credentials.
10. Apply retention and deletion policies without corrupting the remaining
    history or weakening integrity.
11. Report storage, integrity, access, and retention failures without
    disguising them as successful audit operations.

The audit subsystem does not decide whether an operation is authorized. That
decision belongs to the Configuration authorization policy. The audit store
records the decision and its outcome; it must not become an alternate
authorization engine.

## 4. Public API surface

### 4.1 Namespace and include discipline

The public declarations belong in
`GPlatform::Configuration`. The header must be self-contained and compile
when included by itself. It should include only the standard-library headers
required by its declarations.

Use `#pragma once` or the repository's single established header-guard
convention. Keep implementation-only helpers, file-format details, OS handles,
cryptographic keys, and private serialization types out of this header.

### 4.2 ConfigurationAuditResult

The result classification must distinguish at least:

- `Allowed`: an authorization decision permitted an operation; this does not
  by itself mean the operation completed.
- `Denied`: an authorization decision rejected an operation.
- `Succeeded`: the audited operation completed successfully.
- `Failed`: the audited operation was attempted but did not complete.

These values are not interchangeable. An authorization event and a later
operation outcome may be separate records, linked by correlation identity.
The API must not infer success merely because authorization was allowed.

If the result vocabulary is extended, its serialized representation must be
versioned and unknown values must be rejected or handled by an explicitly
documented forward-compatibility rule. Numeric enum ordinals must not be
persisted as an undocumented wire format.

### 4.3 ConfigurationAuditEvent

An event represents one immutable audit fact. The public event model should
provide, directly or through a versioned equivalent, the following information:

| Field | Required meaning |
|---|---|
| Event identity | Globally unique, stable identifier for deduplication and references. |
| Event time | UTC Unix epoch timestamp at millisecond or finer resolution, with a documented clock source. |
| Principal | Stable identifier of the authenticated actor; never a password, token, or client-supplied credential. |
| Organization | Trusted organization boundary, if applicable. |
| Tenant | Trusted tenant boundary, if applicable. |
| Action | Bounded, stable action code such as configuration read, write, apply, import, export, secret reveal, or audit administration. |
| Resource | Canonical resource identifier or a documented non-sensitive resource scope. |
| Result | One of the defined decision/outcome classifications. |
| Reason | Stable, non-sensitive reason code; human-readable detail may be additional but must be bounded and sanitized. |
| Correlation identity | Identifier connecting events from the same request, transaction, or distributed workflow. |
| Configuration revision | Revision observed or committed by the operation, when relevant. |
| Context | Optional, explicitly approved metadata such as application, environment, device, workspace, session, or policy scope. |
| Schema version | Version needed to decode and interpret the event record. |
| Sequence/integrity metadata | Store-assigned sequence and integrity-chain metadata where supported by the selected store contract. |

An implementation may preserve source compatibility through optional fields,
a nested metadata object, or a versioned event type. It must not silently
reinterpret an existing field or change the meaning of existing result values.

Timestamps are evidence, not a globally reliable ordering primitive. The store
must provide a deterministic append sequence (or equivalent ordering token)
so events with equal timestamps and events observed under clock skew remain
ordered. Event identity and sequence must not be derived solely from wall-clock
time.

### 4.4 ConfigurationAuditStore

The store abstraction must define these semantic operations:

- `IsDurable()`: reports whether successful append completion meets the
  documented durability contract required by production mode. It must not
  return true merely because data was written to a userspace buffer.
- `Append(event, error)`: accepts one immutable event or reports failure.
  Success means the record is committed to the store at the durability level
  promised by the implementation. Partial writes must never be reported as
  successful records.
- `Query(from, to, limit, error)`: returns events within a documented
  interval, in deterministic order, with a strict and testable limit. A zero
  endpoint may represent an unbounded endpoint only if that behavior is
  documented consistently. Invalid ranges and invalid limits must be handled
  explicitly.
- `PruneBefore(cutoff, error)`: applies the configured retention boundary
  without silently deleting newer records, publishing a partial replacement,
  or leaving the store in an ambiguous state.
- `Export(from, to, output, error)`: emits a versioned, deterministic
  representation of exactly the authorized interval. Export must not bypass
  access control, retention, redaction, or integrity verification.

The interface must document thread-safety, process-safety, ownership, error
semantics, ordering, time-bound inclusivity, limit behavior, and durability.
If the interface remains synchronous, implementations must bound blocking
work and document the expected latency characteristics. An asynchronous
implementation must expose completion semantics that do not weaken the
meaning of a successful append.

### 4.5 Factory

A factory such as
`CreateFileConfigurationAuditStore(std::string path)` must validate its
arguments and return an unusable/null result or a typed error when it cannot
construct a valid store. It must not claim that a store is durable until the
implementation can meet its durability and integrity contract.

The factory must not create a publicly accessible directory, follow an
untrusted symbolic link or reparse point, silently change the requested path,
or fall back to an insecure location. The resolved path and its security
assumptions must be documented by the concrete implementation.

## 5. Security and privacy invariants

These invariants are mandatory across append, query, export, diagnostics,
crash handling, and tests.

### 5.1 Never record configuration values or secrets

Audit records must contain metadata about an operation, not the values being
read or written. Never persist:

- plaintext secret values, access tokens, passwords, private keys, or
  authentication headers;
- previous or proposed configuration values, including non-secret values,
  unless a separate, explicitly reviewed product requirement authorizes a
  narrowly scoped disclosure;
- serialized snapshots, profile contents, import payloads, or backup payloads;
- raw exception messages or external error strings that may embed values;
- secret-bearing paths or identifiers when their names themselves reveal
  sensitive information.

Use stable action/reason codes and canonical resource identifiers. Redaction
must occur before data reaches the audit event, not only during export or UI
rendering. Tests must plant recognizable secret canaries and prove their
absence from the on-disk record, query result, export, diagnostics, and error
paths.

### 5.2 Trusted identity and tenant boundaries

Principal, organization, tenant, and roles must originate from trusted host
authentication and Configuration context. Never trust an identity, tenant, or
role asserted only by an untrusted UI, serialized event, or client request.

Audit queries and exports must be authorized independently from configuration
reads. A principal's ability to read configuration does not imply permission
to read or export audit records. Cross-tenant access must be denied by default.

### 5.3 Least privilege and safe errors

The store must not expose filesystem paths, cryptographic material, raw
configuration data, or implementation secrets in public error messages.
Errors should use stable codes and safe context. Detailed diagnostics must be
restricted and must not contain event payloads or credentials.

Audit storage permissions must be private to the owning application identity
and any explicitly authorized administrative identity. File and directory
ownership, permissions, symbolic-link/reparse-point behavior, and path
replacement attacks must be handled explicitly on every supported platform.

### 5.4 Integrity and tamper evidence

A production-grade durable store must detect malformed, truncated, reordered,
deleted, or modified records. The selected design should provide authenticated
records and a verifiable chain or equivalent tamper-evident structure, using
keys protected by the platform security boundary.

Integrity metadata must bind the canonical event bytes, schema/format version,
store identity, and sequence position. Verification must use constant-time
comparison where secret-derived authentication tags are compared. Key
creation, storage, rotation, recovery, and loss behavior must be documented.

A plain append-only text file is not, by itself, proof against deliberate
tampering. If a deployment uses a store without tamper-evidence, that
limitation must be explicit and the store must not advertise stronger
guarantees than it provides.

### 5.5 Resource-exhaustion resistance

Bound event field lengths, encoded record size, query result count, export
size, parsing depth, and retention work. Reject invalid UTF-8 or define a
canonical encoding policy. Do not allow an untrusted caller to force unbounded
memory allocation, pathological parsing, or unbounded disk growth.

## 6. Persistence, durability, and recovery

A successful append must have a precise commit point. The implementation must
define whether it guarantees process-crash durability, operating-system-crash
durability, and power-loss durability on each supported platform. The
`IsDurable()` capability must reflect the actual guarantee, not an
aspirational label.

The persistence design must address:

- append atomicity and partial-write recovery;
- explicit record framing, lengths, format version, and integrity metadata;
- safe handling of a final incomplete record after a crash;
- corruption in the middle of the log (never silently skip it and present an
  apparently complete history);
- concurrent writers in one process and across processes where supported;
- unique temporary files for compaction or retention;
- flush and directory-metadata durability when replacing files;
- crash-safe publication and recovery of replacement files;
- disk-full, permission, device-removal, and I/O failure behavior;
- bounded startup verification and a documented strategy for large histories;
- backup, restore, and key-rotation interactions.

Recovery must distinguish a recoverable incomplete tail from authenticated
corruption or tampering. A recoverable tail may be truncated only under a
documented recovery policy that preserves evidence and reports the recovery.
Authenticated corruption must fail closed for security-sensitive production
use. The system must never silently recreate an empty audit log after a
verification or read failure.

Retention/compaction must use a crash-safe replacement protocol. It must not
delete the only valid copy before the replacement is fully written, flushed,
verified, and atomically published. Temporary names must be unique per
operation; cleanup failures must be reported. Cross-process writers must be
serialized or use a storage primitive with equivalent guarantees.

## 7. Ordering, query, and export semantics

- Events must be returned in deterministic append order, with a stable
  tie-breaker.
- Time filtering must define whether each boundary is inclusive and how a
  zero/unbounded endpoint is represented.
- A limit must never be exceeded. The ordering of the selected subset must be
  deterministic.
- Invalid ranges, oversized limits, corrupt records, and I/O failures must
  return explicit errors, not partial success disguised as a complete result.
- Export must use a versioned format, deterministic field encoding, stable
  line/record boundaries, and explicit character-encoding rules.
- Export must verify record integrity before emitting the data.
- Export must apply the same privacy policy as query and must not introduce
  plaintext configuration values.
- Exported files and in-memory export buffers must be treated as sensitive
  operational records and protected accordingly.
- A caller must not be able to use a broad time range or unlimited query to
  exhaust memory or disk.

If pagination is required for large deployments, it must use an opaque,
stable cursor tied to the store identity and query parameters rather than
relying on mutable offsets.

## 8. Retention, deletion, and legal preservation

Retention is a governance operation, not an ordinary file cleanup. It must be
authorized, observable, and deterministic.

The policy must define:

- minimum and maximum retention periods;
- whether different event classes have different retention schedules;
- legal hold or incident-preservation behavior;
- who may request pruning and who may approve it;
- whether pruning is irreversible and how that is communicated;
- how backups and replicas are brought into policy;
- how deletion is represented in the integrity history;
- how a retention operation is audited without recursively requiring an
  impossible audit of its own completion.

Pruning must not remove records newer than the requested cutoff. It must not
publish a partially written replacement. If retention fails, the caller must
receive failure and the prior valid history must remain readable. If the
storage format is hash-chained, the retained segment must carry a verifiable
checkpoint or signed anchor so deleting older records does not make the
remaining history unverifiable.

## 9. ConfigurationService integration

The Configuration service is the policy enforcement and orchestration
boundary. Its responsibilities include:

1. Obtain the audit store through explicit dependency injection.
2. Construct audit facts only from trusted principal and context data.
3. Record authorization decisions and operation outcomes as distinct facts
   when both are relevant.
4. Bind successful state-changing operations to the committed configuration
   revision, not merely the revision observed before the operation.
5. Avoid recording configuration values, secret material, raw payloads, or
   untrusted error text.
6. Authorize audit read, export, and retention operations with dedicated
   permissions and fail-closed policy behavior.
7. Prevent production mode from being enabled unless the required policy,
   storage, integrity, and durability capabilities are present.
8. Make audit-write failure visible to the caller and operational diagnostics.

Audit I/O should not run while holding broad Configuration state locks unless
the locking contract proves this is necessary and deadlock-safe. Capture the
immutable event and required store reference under the appropriate lock, then
perform potentially blocking persistence outside unrelated state locks.
Concurrency must preserve the causal relationship between the configuration
revision and the corresponding event.

The product must explicitly define its failure policy. For security-sensitive
production operations, inability to persist a required audit event must not be
silently ignored. The service must either reject the operation before its
irreversible commit or use a transactional/outbox design that guarantees the
audit event is durably committed with the operation. The chosen policy must
avoid the impossible state where a configuration change succeeds but its
required audit record is silently lost.

Denied attempts must be recorded where possible. If the audit store itself is
unavailable, the service must return a safe failure and expose a separately
protected operational signal; it must not claim that the denied attempt was
durably audited.

## 10. Concurrency and lifecycle

The concrete store must define and test:

- concurrent append calls from multiple threads;
- query concurrent with append;
- export concurrent with append;
- retention concurrent with append and query;
- multiple processes writing the same store, if supported;
- shutdown during append, flush, query, and retention;
- safe destruction while no operation is in flight;
- behavior after fork/process restart where applicable;
- lock acquisition order and timeout/failure behavior.

No caller-owned string, reference, or buffer may be retained after the
synchronous operation returns unless ownership transfer is explicit. Returned
events and export buffers must own their data. The store must not return
references into mutable internal buffers.

## 11. Platform implementation boundary

The public API is portable. Concrete implementations may use platform-native
primitives behind the interface:

- Windows: private ACLs, safe handle-based file operations, reparse-point
  defenses, durable flush, and an OS-protected integrity key.
- Android: application-private storage, Android Keystore-backed integrity
  keys, and lifecycle-aware handling of key invalidation.
- POSIX platforms: owner-only directories/files, no-follow file opening,
  ownership validation, durable file and directory synchronization, and
  protected key storage.

A platform implementation must document its exact guarantees and limitations.
A generic fallback must never downgrade permissions, encryption, integrity,
or durability silently. Unsupported guarantees must be reported explicitly.

## 12. Testing requirements

Tests must validate observable behavior, not merely the presence of classes,
methods, files, or comments. The active test inventory and CMake registration
must be updated together whenever audit tests are added, renamed, or removed.

### 12.1 Unit and contract tests

- Event field validation, canonical encoding, and decoding.
- Every result value and unknown/future result handling.
- Empty and oversized fields, invalid encodings, malformed records.
- Timestamp range boundaries, zero/unbounded endpoints, and limit behavior.
- Deterministic ordering when timestamps collide.
- Event identity uniqueness and sequence monotonicity.
- Query/export equivalence for the same interval.
- Empty store, missing file, invalid path, and invalid factory arguments.

### 12.2 Security tests

- No secret canary appears in stored bytes, queries, exports, or diagnostics.
- Cross-tenant and unauthorized audit read/export/prune are denied.
- Principal and context values are taken from trusted sources.
- Symlink/reparse-point, directory replacement, file replacement, and
  permission attacks are rejected.
- Tampered, reordered, truncated, deleted, or malformed records are detected.
- Integrity key loss, wrong key, key rotation, and old-key verification have
  explicit fail-closed behavior.
- Error messages do not reveal paths, secrets, or raw event payloads.
- Export output is safe, versioned, and deterministic.

### 12.3 Persistence and failure-recovery tests

Inject failures at each write, flush, close, rename, directory-sync, read,
verify, and cleanup boundary. Include disk-full, permission denial, partial
write, process termination, and restart cases.

Prove that:
- an append is either committed according to its stated durability contract
  or reported as failed;
- a crash cannot make a partial record look complete;
- recovery does not silently erase or skip corruption;
- failed retention leaves the previous valid log available;
- successful retention preserves the verifiable retained history;
- no stale temporary file is mistaken for the active store.

### 12.4 Concurrency and stress tests

- Multi-thread append with unique event identities and no lost/duplicated
  committed records.
- Query/export while append is active.
- Retention while readers and writers are active.
- Multi-process writer tests where cross-process support is claimed.
- Long-running stress with bounded memory, file descriptors, and lock time.
- Large-history query/export pagination and predictable resource limits.

### 12.5 Integration and production-gate tests

- ConfigurationService emits correct allowed, denied, succeeded, and failed
  facts for representative operations.
- Revision and correlation identity match the actual operation.
- Audit-store failure follows the declared fail-closed/transactional policy.
- Production mode rejects non-durable or untrusted stores.
- Dedicated audit permissions are enforced for query, export, and retention.
- Installed-package consumer can include and use the public header.
- Every supported platform implementation is tested on its actual runtime;
  source inspection or host-only tests do not prove device/OS behavior.

## 13. Build, packaging, and compatibility

The public header must be included in the Configuration module's exported
include surface and installed package. The implementation must be linked
through the Configuration target without forcing consumers to include
platform-specific headers or private source directories.

The package must expose all transitive dependencies required by the public
API, but must not leak private implementation dependencies. A clean external
consumer test must include the header through the installed package.

Any change to public declarations must be reviewed for source and ABI
compatibility. Persisted audit formats are independent of C++ object layout:
never serialize raw struct memory, compiler enum ordinals, pointers, or
implementation-defined representations. Format migrations must be explicit,
versioned, testable, and non-destructive.

## 14. Operational observability

The subsystem should expose bounded, non-sensitive operational diagnostics:
append failures, verification failures, recovery actions, retention outcomes,
query/export failures, queue depth if asynchronous, and storage health.
Diagnostics must not recursively write sensitive audit payloads into ordinary
logs.

Operators must be able to distinguish:
- audit store unavailable;
- audit record rejected as invalid;
- integrity verification failed;
- recoverable incomplete tail detected;
- retention failed;
- query/export denied;
- durability guarantee unavailable.

Monitoring must not imply that an event was recorded merely because an
attempt was made. Metrics and status names must distinguish attempted,
accepted, durably committed, and failed events.

## 15. Non-goals and prohibited shortcuts

The audit subsystem must not become:

- a replacement for the Configuration authorization policy;
- a general-purpose debug logger;
- a place to store configuration snapshots or secret values;
- an unbounded in-memory queue with best-effort disk flushing;
- a text file whose successful open is treated as durable persistence;
- an export endpoint that bypasses authorization or redaction;
- a retention routine that deletes the old file before validating its
  replacement;
- a system that silently ignores append, verification, or recovery failures.

Do not claim tamper-proofing, power-loss durability, multi-process safety,
compliance certification, or platform coverage unless corresponding
implementation and tests prove those guarantees.

## 16. Definition of done

The contract is satisfied only when all of the following are true:

- The public API is self-contained, portable, documented, and packaged.
- Event facts are immutable, attributable, correlated, revision-aware, and
  free of configuration values and secrets.
- The store's durability, integrity, ordering, concurrency, and error
  semantics are explicit and verified.
- Query, export, and retention are bounded, authorized, deterministic, and
  privacy-safe.
- Crash recovery and tamper detection do not silently lose or rewrite history.
- ConfigurationService integration preserves causal correctness and the
  declared audit-failure policy.
- Unit, security, integration, concurrency, stress, and failure-recovery
  tests exercise real behavior.
- Production mode checks actual capabilities rather than trusting labels.
- Documentation, test matrix, CMake registration, and installed-package
  behavior agree with the implementation.

A requirement that has only been documented is not an implemented feature.
A test source that is not built and executed is not proof of behavior.
A successful compile is not proof of durability, integrity, security, or
runtime correctness.
