# ConfigurationService.cpp — Architectural Contract and Production Design

> **Document type:** normative, file-specific architecture specification  
> **Implementation unit:** `src/Core/ConfigurationService.cpp`  
> **Public contract:** `include/GPlatform/Configuration/ConfigurationService.hpp`  
> **Module:** Level 1 — Foundation / Configuration  
> **Language baseline:** C++20  
> **Status vocabulary:** “MUST”, “MUST NOT”, “SHOULD”, and “MAY” are normative requirements.

This document specifies what `ConfigurationService.cpp` is required to be as the authoritative orchestration implementation for the Configuration subsystem. It is a target-state contract, not a claim that every requirement is already implemented or verified. The implementation, tests, build registration, and platform integrations must converge on this contract. A declaration, test filename, documentation statement, or successful compilation alone is not proof of runtime behavior.

---

## 1. Executive responsibility

`ConfigurationService.cpp` is the application-facing orchestration boundary for the Configuration domain. It coordinates configuration state, schema governance, contextual resolution, transactions, validation, authorization, secret access, profile activation, persistence, migration, recovery, apply consumers, audit, change notifications, and diagnostics.

It is not a second implementation of the stores, resolver, validator, serializer, profile repository, backup repository, secret protector, or EventBus. Those components own their specialized algorithms and durable formats. The service owns the policy and ordering with which those capabilities are combined into one coherent configuration lifecycle.

The service MUST provide one authoritative state transition path. Every mutation—ordinary write, secret write, erase, profile activation, backup restore, schema default materialization, and migration publication—must obey the same revision, validation, authorization, apply, audit, event, and dirty-state invariants appropriate to that operation.

The central guarantee is:

**A caller must never observe a configuration revision that is invalid, unauthorized, only partially applied to registered consumers, or represented inconsistently by the service's public state.**

Persistence is a separate, explicit boundary: an accepted in-memory commit is not automatically a durable save. The API and diagnostics must distinguish these states precisely.

## 2. Architectural placement and dependency direction

The service belongs to Level 1 Foundation. It may depend on other Level 1 Configuration contracts and lower-level Foundation capabilities, but it MUST NOT depend on Level 2 or higher application systems.

The service is the façade/orchestrator over these module-owned responsibilities:

| Collaborator | Owns | Service responsibility |
|---|---|---|
| `ConfigurationSchema` | Rules, constraints, sensitivity, mutability, schema revision | Govern schema changes and validate schema/state transitions |
| `ConfigurationValidator` | Typed, nested, contextual, and cross-key validation | Invoke validation at every trust boundary |
| `ConfigurationTransaction` | Caller-local write set and base revision | Enforce conflict detection and commit semantics |
| `ConfigurationStore` | Snapshot load/save contract | Coordinate load/save and persisted revision |
| `ConfigurationResolver` | Provider layers, precedence, provenance, decision trace | Supply stable context and validate resolved values |
| `ConfigurationProfileStore` | Durable profile repository, import/export, profile migrations | Authorize and coordinate profile lifecycle |
| `ConfigurationMigration` | Version-to-version transformation chain | Select target version and run migrations safely |
| `ConfigurationApplyCoordinator` | Consumer prepare/stage/commit/rollback protocol | Define the candidate change set and publish only after successful staging |
| `ConfigurationWatcher` | In-process observer subscriptions | Dispatch redacted notifications outside service locks |
| `ConfigurationPolicy` | Principal-aware policy decisions | Build complete authorization requests and fail closed |
| `ConfigurationAuditStore` | Durable audit append/query/export/retention | Require audit durability where the operation's contract requires it |
| `ConfigurationSecretValue` and secret protectors | Secret lifetime and platform cryptography | Enforce the secret API boundary and minimize plaintext lifetime |
| `ConfigurationBackupRepository` | Authenticated versioned backups and restore previews | Coordinate snapshot/preview/commit and protect current state |
| `ConfigurationDiagnostics` | Operational counters and safe status | Record outcomes without leaking configuration contents |

The service MUST NOT:
- duplicate file serialization, cryptographic envelopes, profile persistence, or provider precedence algorithms;
- access a persistence file directly when a store abstraction owns it;
- use EventBus as a replacement for direct in-process API calls;
- let UI, Player, Engine, Cooker, or project systems become hidden owners of configuration state;
- expose internal mutable references to collaborators or callers;
- introduce an upward dependency on systems in higher Levels.

The public header remains the API contract. Non-template orchestration and implementation details belong in this translation unit or in the dedicated implementation unit that owns the corresponding subsystem.

## 3. Core state model and invariants

The service coordinates one authoritative committed snapshot and the metadata needed to interpret it.

### 3.1 Authoritative snapshot

The committed snapshot consists conceptually of:
- typed key/value data;
- monotonically increasing configuration revision;
- persisted format version;
- active profile identity;
- per-key provenance/source metadata;
- secret-key metadata required by the store contract;
- integrity/authentication/secret-upgrade metadata needed during controlled migration.

The service MUST keep the snapshot internally coherent. The public `Snapshot()` view MUST be immutable-by-value and redacted. It MUST NOT expose plaintext secrets, mutable aliases, internal store handles, or mutable schema internals.

### 3.2 Revision invariants

- Every effective committed state mutation advances the revision exactly once.
- A no-op write does not advance the revision and does not emit a false change event.
- Revision overflow is a hard failure; wraparound is forbidden.
- A transaction is bound to the revision at which it began.
- A transaction based on a stale revision fails with a conflict and has no partial effect.
- Profile identity, active-profile key ownership, values, and provenance are published as one coherent state transition.
- A failed validation, authorization, audit precondition, consumer prepare, or persistence-required migration MUST NOT publish the candidate snapshot.
- The persisted revision is distinct from the in-memory revision. Dirty state is derived from their relationship and must remain correct when newer writes race with an earlier captured save.

### 3.3 Schema and context revisions

Schema and context changes can alter the meaning or validity of a resolution without changing the stored values. The service MUST therefore track their revisions independently from the configuration value revision.

A resolution attempt MUST be associated with the exact schema and context revisions used to compute it. If either changes before the result is accepted, the attempt must be discarded and recomputed or returned as a defined conflict. A stale result must never be silently published.

### 3.4 Provenance

Every value exposed through resolution SHOULD identify its source, including the selected provider/profile/runtime/snapshot layer and the applicable precedence decision. Provenance is operational metadata, not authorization. Knowing a source does not grant access to the value.

The service MUST preserve provenance across save/load and profile activation wherever the persistence contract defines it. It MUST NOT fabricate a source when provenance is unknown; use an explicit unknown/unspecified marker.

## 4. Lifecycle and composition

The service must have an explicit lifecycle controlled by the host composition root. Construction alone does not mean that the service is ready for production traffic.

The expected lifecycle is:

1. **Construct:** receive or later attach the required store and module-owned collaborators.
2. **Configure context:** establish application, environment, platform, project, user, organization, tenant, device, workspace, session, task, policy scope, and feature context as applicable.
3. **Register schema:** register typed rules, constraints, sensitivity, mutability, ownership, and production requirements.
4. **Register migrations:** install every supported migration edge and set a monotonically non-decreasing current format version.
5. **Attach providers and profile/backup/audit facilities:** validate ownership, capabilities, and compatibility.
6. **Register apply consumers:** register stable consumer identities before applying configuration to runtime components.
7. **Load:** read, authenticate, decode, migrate, validate, and stage the persisted snapshot.
8. **Enable production mode:** verify the complete fail-closed production contract and freeze security-sensitive configuration.
9. **Ready:** expose the service to ordinary callers.
10. **Operate:** resolve, read, transact, apply, notify, audit, and persist.
11. **Quiesce:** stop accepting new writes, allow or cancel in-flight work under an explicit policy, and perform a final flush if required.
12. **Shutdown:** release collaborators and sensitive transient state in a deterministic order.

The host MUST NOT treat a partially configured service as production-ready. Required dependencies must be validated before readiness is announced. Missing optional capabilities must be reported as unavailable, not silently represented as working.

The service SHOULD expose or integrate with a lifecycle/readiness status that distinguishes at least: constructed, configuring, loading, ready, degraded, shutting down, and stopped. A failed load or failed production-contract check must not be mislabeled as ready.

## 5. Thread-safety and lock discipline

The service is concurrently callable unless an API explicitly documents a narrower contract. Thread safety must be achieved through a documented lock hierarchy and immutable snapshots, not by holding one global mutex across arbitrary external code.

### 5.1 Lock ownership

The implementation may use separate synchronization for:
- committed state/schema/context/diagnostics;
- serialized state-changing operations;
- lifecycle-owned collaborators and migration registration;
- profile activation ordering;
- ordered profile event draining;
- resolver/provider internals;
- apply coordinator internals.

Each protected field must have exactly one documented synchronization owner. No field may rely on an undocumented assumption that “the caller probably holds another mutex.”

### 5.2 Lock ordering

The lock hierarchy MUST be written down next to the implementation and kept consistent. In particular:
- no watcher callback, EventBus publisher, policy implementation, provider, apply consumer, store I/O, audit I/O, or profile callback may run while the primary state mutex is held;
- no external callback may be invoked while holding a lock that the callback could re-enter through the service;
- lifecycle and state locks must not be acquired in inconsistent opposite orders;
- lock acquisition must be bounded and deadlock-free under concurrent load;
- state needed by an external call should be copied into an immutable local snapshot while locked, then used after releasing the lock.

### 5.3 External callbacks

Every external collaborator is a failure boundary. Exceptions must be contained at the service boundary and translated into a defined error/diagnostic outcome. A callback must not be able to corrupt the committed snapshot by mutating shared internal state.

The service MUST document whether a callback is synchronous, whether it can re-enter, whether it is cancellable, and what happens if it blocks or throws.

## 6. Schema governance and defaults

Schema registration defines the legal configuration contract. It is not merely a convenience for typed getters.

Each rule SHOULD describe:
- canonical path and owner/domain;
- expected type and nested shape;
- required/optional status;
- default value where safe;
- allowed values and numeric/string/collection bounds;
- contextual applicability (application, environment, platform, features, and scope);
- mutability class: mutable, startup-only, or immutable;
- sensitivity/privacy classification;
- deprecation and migration metadata;
- production policy and compatibility requirements.

### 6.1 Define operation

Defining a rule must be a candidate operation:
1. validate the path and rule metadata;
2. reject invalid sensitivity/default combinations;
3. build a candidate schema;
4. validate the candidate state against the candidate schema;
5. materialize a default only according to the defined default semantics;
6. compute the exact change set;
7. stage all affected apply consumers if the default changes runtime-visible state;
8. atomically publish schema and state;
9. commit staged consumers;
10. dispatch notifications outside locks.

A failed step must leave the prior schema and snapshot intact. A populated public value must never be silently reclassified as secret; that requires an explicit, reviewed migration through the secret-storage boundary.

### 6.2 Closed schema

Production configurations SHOULD use a closed schema that rejects unknown keys. Unknown-key policy must be fixed before production readiness. Enabling a closed schema over existing state requires validating every existing key first. Reopening a production schema must be forbidden.

### 6.3 Schema evolution

Schema evolution must be compatible with persisted format evolution. Renaming, deleting, splitting, or changing the type/sensitivity of a key requires an explicit migration and compatibility test. Defaults must not overwrite an explicit persisted or user-provided value unless the migration contract explicitly says so.

## 7. Read and resolution semantics

The service provides distinct read concepts; their semantics must remain unambiguous.

### 7.1 Direct snapshot reads

A simple read returns the committed snapshot value, not an arbitrary provider result. Sensitive values are redacted from ordinary read paths. Missing keys are distinguishable from present null values.

### 7.2 Authorized reads

Principal-aware reads must:
1. validate path and principal identity;
2. identify the resource's sensitivity and policy requirements;
3. evaluate a fail-closed policy decision against a captured context;
4. obtain the value from a stable snapshot;
5. append the required audit record;
6. return the value only if the required audit durability condition is met.

A policy decision must include principal, permission, resource, organization/tenant context, and correlation identity. Empty or malformed principal identity is denied. Policy callbacks execute outside the state mutex.

### 7.3 Provider resolution

Resolution evaluates provider layers according to the resolver's explicit precedence and override policy. The service must:
- pass an immutable context snapshot;
- capture schema/context revisions before provider evaluation;
- run providers outside the primary state lock;
- validate the selected value against the matching schema rule and context;
- verify that the schema/context revisions remain current before accepting the result;
- return provenance and a decision trace;
- redact sensitive values on all non-secret resolution surfaces;
- fall back to the committed snapshot only according to the documented resolver contract.

Provider failure, provider absence, a provider returning “not found,” and a provider returning an invalid value are different conditions and must not be collapsed into one misleading success path. Retry/re-evaluation must be bounded under continuous context/schema churn.

Provider registration requires a stable non-empty identity, valid scope, explicit layer kind/priority, and override policy. Duplicate identities must be rejected deterministically. Removing a provider must not invalidate a result already returned by value.

## 8. Transaction and commit protocol

All writes must converge on one internal commit protocol. Public convenience methods must not bypass it.

### 8.1 Begin transaction

A transaction captures:
- base configuration revision;
- a local write set;
- operation kind (set/erase);
- any explicit caller intent needed for authorization and audit.

It must not hold the service mutex for its lifetime. It is an isolated proposal, not a mutable view into live service state.

### 8.2 Commit phases

A successful commit follows this ordered protocol:

1. **Serialize writers:** acquire the state-transition serialization mechanism.
2. **Check transaction state:** reject already-consumed transactions.
3. **Check base revision:** reject stale transactions before side effects.
4. **Validate identity and permissions:** authorize every changed resource and the apply operation where required.
5. **Enforce secret boundary:** reject secret writes through ordinary APIs.
6. **Check mutability:** enforce immutable and startup-only rules.
7. **Build candidate snapshot:** copy the minimum required state and securely manage sensitive temporary copies.
8. **Apply write set:** compute effective changes only; preserve provenance semantics.
9. **Validate complete candidate:** validate the resulting snapshot, not just individual writes.
10. **Compute change set:** include values, source changes, active profile metadata, and all affected keys.
11. **Stage consumers:** run Prepare/Stage outside the state lock. Every staged consumer must have a rollback path.
12. **Persist required authorization/audit intent:** if the operation requires durable audit-before-commit, failure aborts publication.
13. **Recheck invariants:** verify the expected base revision/schema/context assumptions remain valid.
14. **Publish atomically:** swap the candidate snapshot and related metadata under the state lock.
15. **Commit staged consumers:** this phase must be non-throwing/non-failing by contract because publication has occurred.
16. **Finalize transaction:** mark it consumed exactly once.
17. **Append completion audit:** record the final outcome according to audit policy.
18. **Notify:** deliver watchers and EventBus notifications outside locks.

Any failure before publication must roll back staged consumers and leave the old snapshot authoritative. The implementation must preserve the original failure while also collecting rollback failures. If rollback itself fails, the service must enter a defined degraded/reconciliation state; it must not claim that the runtime is fully consistent.

### 8.3 No-op and atomicity

A write of the same value is a no-op unless provenance/profile metadata or another explicitly modeled property changes. A no-op does not emit an ordinary value-change event.

The commit protocol must provide a single linearization point for the published revision. Readers see either the complete old snapshot or the complete new snapshot, never an intermediate mixture.

## 9. Apply-consumer coordination

Configuration changes often alter runtime behavior. The service must not publish a new revision while registered consumers are left partially configured.

Each apply consumer has:
- stable unique identity;
- explicit dependency/order metadata where needed;
- a Prepare/Stage operation over an immutable change set;
- a bounded cancellation/deadline contract;
- a rollback operation for staged but unpublished work;
- a non-throwing commit/finalize operation;
- a structured result with status and safe diagnostics.

The coordinator determines a deterministic dependency order. Cycles, duplicate identities, missing required dependencies, and invalid consumer state must fail before publication.

A consumer must stage its new state privately and expose it only during the commit phase. A failed Prepare/Stage causes reverse-order rollback of every successfully staged consumer. Rollback errors must be collected, not silently discarded.

The service should record duration, consumer outcomes, cancellation, and failure category. Diagnostics must distinguish prepare failure, rollback failure, and successful publication. A successful configuration commit means the apply coordinator's required commit contract was satisfied—not merely that callbacks were invoked.

## 10. Secret and sensitive-value contract

Secrets are configuration data with a stronger access and lifetime contract, not ordinary strings with a special label.

### 10.1 Classification

Sensitivity is defined by schema. Confidential and sensitive values must be treated as protected across:
- ordinary Get/Resolve/Snapshot;
- change events and watcher payloads;
- apply change sets unless a consumer is explicitly trusted and has a narrowly scoped secret capability;
- diagnostics and error messages;
- audit records;
- profile export/import and compare;
- backups and persistence;
- crash/recovery and migration paths.

No path may infer sensitivity solely from a key's spelling.

### 10.2 Secret APIs

Secret read/write/erase operations require an explicit secret API and principal-aware authorization in production. Legacy string-principal callbacks may exist only as a constrained compatibility mode and must be disabled when principal-aware policy or production mode is enabled.

A secret read requires a dedicated reveal permission. Secret write and erase require their corresponding permissions. Missing policy, missing principal identity, unavailable audit, or unknown sensitivity must fail closed.

### 10.3 Memory handling

Plaintext secret lifetime must be minimized:
- use move-only secure wrappers for returned secret material;
- wipe owned temporary values on all success and failure paths;
- avoid whole-snapshot plaintext copies when a redacted/public snapshot can be built field-by-field;
- never capture plaintext in asynchronous callbacks or event queues;
- never log plaintext, serialized secret values, key material, or protected envelopes;
- document that copies made by external consumers are outside the service's ability to wipe.

Secure erase is best-effort within the guarantees of the platform/compiler/runtime and must not be described as a universal guarantee against every copy, swap file, dump, or hardware remanence scenario.

### 10.4 Persistence protection

The store/protector owns authenticated encryption and platform key handling. The service ensures that every schema-sensitive value is marked and routed through the protected persistence path, and rejects ambiguous metadata/envelope combinations during load. Production readiness requires the configured store to prove authenticated integrity and the secret protector to be suitable for the target platform.

## 11. Authorization and durable audit

The service must enforce deny-by-default authorization whenever policy mode or production mode is active.

Authorization requests must carry:
- authenticated subject;
- organization and tenant;
- correlation identifier;
- permission;
- canonical resource path;
- captured configuration context;
- operation-specific metadata where applicable.

The service must authorize each changed key, not just the transaction as a whole. Profile, backup, audit, secret, import/export, and restore operations use their own resource namespaces and permissions.

Audit is a security control, not optional logging. Audit events must be value-free and must never contain secret plaintext, ordinary sensitive values, serialized snapshots, or authentication material. They should record actor, tenant/organization, correlation ID, action, resource, outcome, reason category, timestamp, and relevant revision.

For operations configured to require audit-before-disclosure or audit-before-commit, failure to append the required durable audit record aborts the operation. Completion audit failure after an already published commit must be surfaced as an audit integrity/degraded condition; it cannot be represented as if the committed configuration had been rolled back.

Audit query/export/retention require explicit permissions and bounded result sizes. Retention must follow the configured policy and must itself be audited. Time ranges and limits must be validated.

## 12. Profile lifecycle and atomic activation

Profiles are named, scoped, owned configuration sets. Profile storage and profile activation are different responsibilities.

The service must:
- validate profile name, scope, scope identity, owner, and schema compatibility;
- enforce project/user/organization isolation using the captured context;
- authorize register, modify, activate, import, export, compare, and delete operations separately;
- use the persistent profile store as the durable source of truth when attached;
- prevent profile APIs from bypassing principal-aware policy in production;
- preserve the complete set of keys contributed by the previously active profile;
- remove prior-profile contributions that are no longer present;
- apply the new profile through the same transaction/apply protocol as ordinary configuration writes;
- publish active profile identity, values, and per-key provenance atomically;
- serialize concurrent profile activations;
- dispatch the resulting ordered events only after releasing activation and state locks.

A runtime override must not cause a key originally contributed by an active profile to be forgotten when switching profiles. Profile ownership must therefore be tracked independently of the latest value source.

Import must be preview/commit:
1. parse untrusted input with size and format limits;
2. validate the requested profile scope and ownership;
3. produce a preview with a base repository revision and redacted change description;
4. require explicit authorized commit against that same revision;
5. reject stale previews;
6. persist atomically and consume the preview exactly once.

Legacy key/value import is a compatibility path, not the preferred modern profile format. It must reject duplicate keys, malformed values, unsupported schema types, invalid UTF-8, and oversized inputs. Export must enforce ownership and scope authorization and redact or omit secrets by policy.

## 13. Persistence, Load, Save, and Flush

The service owns the lifecycle contract; the store owns the byte-level format and atomic filesystem operations.

### 13.1 Load

Load must:
1. require an attached store;
2. read a complete authenticated snapshot;
3. decode into typed values;
4. capture schema/context and migration registry revisions;
5. reject a persisted format newer than the service supports;
6. run the complete ordered migration chain;
7. validate the migrated candidate against schema and active context;
8. reconcile secret metadata with schema sensitivity;
9. reject ambiguous or mismatched protected-secret envelopes;
10. resolve active profile ownership/provenance where possible;
11. determine whether format, integrity, authentication, or secret metadata requires an upgrade save;
12. construct a redacted apply change set;
13. stage all required consumers;
14. persist required migration/upgrade state before publication where the contract demands it;
15. atomically publish the restored snapshot and persisted revision;
16. commit staged consumers;
17. dispatch restored change notifications outside locks.

A failed load must not replace a previously valid in-memory snapshot. A migration failure must preserve the original persisted file and report the failing migration/version. A loaded snapshot older than the currently committed in-memory revision must not silently roll the service backward.

### 13.2 Save / Flush

Save captures one immutable revision and persists that exact snapshot. It must:
- preserve format version, profile identity, provenance, and required secret metadata;
- avoid exposing plaintext in diagnostics;
- create a required safety backup before replacing durable state;
- use store-level atomic replacement and cross-process coordination;
- record the exact saved revision;
- recompute dirty state against the latest in-memory revision after I/O completes;
- never mark a newer in-memory revision as persisted merely because an older captured revision was saved;
- return explicit failure when backup or primary persistence fails.

Flush is the explicit durability request and should delegate to the same well-defined save protocol. It must not imply that pending asynchronous work has been persisted unless the API actually waits for that work.

### 13.3 Concurrency and crash consistency

The service and store together must support:
- concurrent readers during a save;
- serialized or conflict-detected writers;
- unique temporary files for concurrent processes;
- atomic replacement with platform-appropriate durability barriers;
- recovery from interrupted writes and stale temporary files;
- cross-process locking or a documented single-writer lease;
- detection of external modification and stale snapshots;
- failure injection at every persistence phase.

The service must not invent cross-process guarantees that the selected store does not implement. Production mode should require the appropriate store capability.

## 14. Backup and restore

Backups are authenticated, versioned recovery points. They are not ordinary copies of arbitrary in-memory objects.

Backup creation must use a consistent snapshot and record its revision, format, integrity metadata, timestamp, reason token, and retention metadata. Reason strings must be bounded and non-sensitive.

Restore must be a preview/commit workflow:
- authorize access and management;
- validate backup authenticity and compatibility;
- bind the preview to the current configuration revision and backup identity;
- show a redacted diff;
- create a safety snapshot of the current state before applying;
- reject stale previews or changed base revisions;
- validate the full restored candidate against the current schema/context;
- apply through the same transaction and consumer protocol;
- publish only after successful staging;
- audit preview, success, failure, and safety-snapshot outcomes.

A failed restore must leave the current configuration authoritative. If a failure occurs after a durable backup but before publication, the backup remains a recovery artifact and the operation must report that exact state.

## 15. Change notifications and EventBus integration

Watchers are in-process observers. EventBus is the cross-component notification boundary. Neither is the authoritative state store.

A change event must contain:
- canonical key/resource;
- old/new values only when policy permits;
- operation kind;
- committed revision;
- apply outcome and safe consumer results;
- correlation identity where available;
- redaction metadata sufficient to prevent accidental disclosure.

Sensitive values must be replaced with an explicit redacted representation before any event leaves the service. Event payloads must not carry secret metadata that enables reconstruction.

Notification rules:
- events are emitted only for committed effective changes;
- callbacks execute outside state and serialization locks;
- a watcher failure does not roll back an already committed state;
- watcher and publisher failures are separately diagnosed;
- event order follows committed revision order;
- reentrant writes cannot reorder a previously committed event stream;
- delivery semantics are documented as best-effort unless a durable outbox contract is explicitly implemented;
- no “exactly once” guarantee may be claimed without durable identity, acknowledgement, replay, and deduplication.

If durable change delivery is required, it belongs in a dedicated outbox/journal component. The service must enqueue a durable event record at the correct commit boundary rather than pretending an in-memory callback is reliable delivery.

## 16. Migration and compatibility

Migration registration must be deterministic and immutable once production operation begins. Each migration maps a specific source version to the next supported version and must be:
- explicit and uniquely registered;
- deterministic for the same input;
- bounded in time, memory, and input size;
- validated before and after execution;
- safe for secrets and provenance;
- tested against real historical fixtures;
- failure-atomic with respect to the persisted source;
- observable through safe diagnostics.

The service must reject missing migration edges, cycles, backwards version changes, unsupported future versions, and revision overflow. A migration must not silently discard unknown data unless the compatibility policy explicitly authorizes it.

Format version and configuration revision are different concepts. A format upgrade may require a new revision because persisted representation or metadata changed, but version numbers must never be used as substitutes for state revisions.

## 17. Diagnostics and operational health

Diagnostics must answer operational questions without exposing values:
- load/save attempts, successes, failures, and last successful revisions;
- current in-memory revision and persisted revision;
- dirty state;
- key count and schema/context revisions;
- validation and rejected-update counts;
- apply duration, consumer outcomes, prepare/rollback failures;
- watcher/EventBus failures;
- audit persistence failures;
- profile/import/restore outcomes;
- migration and integrity-upgrade outcomes;
- production readiness and missing capabilities.

Error categories should be stable and machine-readable. Human-readable messages may add context but must not contain secret values, protected envelopes, credentials, or untrusted unbounded input.

Diagnostics must be thread-safe and low overhead. Counters must have defined overflow behavior. Health reporting must distinguish an unavailable optional feature from a required capability failure that makes production mode unsafe.

## 18. Error and result semantics

Every public operation must return a structured result with a stable error category and, where safe, a canonical resource path.

The service must distinguish at least:
- invalid argument/path;
- missing key/profile/provider/store;
- type or schema validation failure;
- authorization/security denial;
- stale transaction or preview conflict;
- unsupported platform/capability/format;
- I/O and durability failure;
- migration/integrity/authentication failure;
- apply prepare/rollback failure;
- cancellation/deadline expiration;
- revision overflow;
- degraded post-commit notification/audit state.

The original cause must be retained when adding contextual information. A failure after publication must be clearly distinguished from a failure before publication. No catch-all handler may turn an exception into a successful empty value.

## 19. Performance and resource bounds

The service must define and enforce limits for:
- key count and canonical path length;
- serialized snapshot size and individual value size;
- nested object/array depth and collection size;
- provider count and resolution duration;
- transaction write-set size;
- profile count, profile size, import size, and pending preview count;
- audit query/export range and result size;
- watcher count and event queue depth;
- apply consumer count and preparation deadline;
- migration execution time and memory;
- backup count and retention storage.

Hot read paths should avoid unnecessary whole-snapshot copies. Writes may use candidate snapshots for strong atomicity, but allocation and copy costs must be measured. Provider calls, store I/O, audit I/O, and user callbacks must not execute while holding the primary state mutex.

Performance claims must be backed by repeatable benchmarks with representative key counts, value sizes, provider layers, concurrency, and platform configurations. No fixed latency target should be invented without a product-level service objective.

## 20. Security threat model and defensive requirements

Treat configuration files, imported profiles, provider values, environment values, and external policy inputs as untrusted until validated.

The service must defend against:
- unauthorized read/write/erase and cross-tenant access;
- secret disclosure through logs, snapshots, events, exports, errors, and diagnostics;
- stale transaction and restore-preview replay;
- schema downgrade and unsupported future formats;
- malformed, oversized, deeply nested, or duplicate-key input;
- tampered persisted data and ambiguous secret metadata;
- provider identity collision and precedence confusion;
- callback reentrancy and denial-of-service through unbounded callbacks;
- TOCTOU between authorization/context capture and commit;
- concurrent save/load and external file modification;
- partial apply and failed rollback;
- audit sink failure and incomplete security evidence.

Authorization must be evaluated against the same context and resource identity that the commit validates. If relevant context or policy revision changes before commit, the service must reauthorize or reject the operation.

Security-sensitive state changes must be frozen before production readiness. Any explicitly supported reconfiguration path must itself be privileged, audited, and atomic.

## 21. Testing contract

Tests must exercise behavior through public APIs and real collaborator boundaries. Tests must not merely assert that a class exists, a function returns a non-empty value, or a CMake target compiles.

### 21.1 Unit tests

- schema registration, default semantics, closed-schema transitions;
- revision monotonicity, overflow, no-op behavior;
- direct, authorized, and secret read/write/erase semantics;
- stale transaction rejection and single-use transaction behavior;
- nested/type/range/contextual/cross-key validation;
- provenance and provider precedence;
- redaction in snapshots, events, diagnostics, and apply change sets;
- profile ownership, scope isolation, activation and removal of old profile keys;
- audit permission, durable-before-read/write behavior, and value-free events.

### 21.2 Integration tests

- service + file store + schema + migration chain;
- service + apply consumers with successful stage/commit;
- failed prepare and reverse-order rollback;
- service + resolver providers and context changes;
- service + profile store and atomic activation;
- service + backup repository and preview/commit restore;
- service + watcher + EventBus publisher;
- installed-package consumer using only exported public targets.

### 21.3 Concurrency tests

- concurrent reads during writes and saves;
- multiple transactions from one base revision;
- concurrent profile activation;
- concurrent provider registration/removal and resolution;
- context/schema change during provider evaluation;
- concurrent Load/Save/Flush policy;
- reentrant watcher and EventBus callbacks;
- shutdown while operations are in flight.

### 21.4 Failure-recovery tests

Inject failures at every boundary:
- store load, decode, authentication, save, flush, rename, and durability barrier;
- each migration step;
- audit append before and after publication;
- consumer prepare, stage, rollback, and commit contract violation;
- watcher and EventBus publisher;
- backup creation, preview validation, and restore;
- allocation failure while building candidate state;
- process interruption between persistence phases.

For each injected failure, assert the exact committed revision, persisted revision, dirty flag, consumer state, emitted events, audit evidence, and recoverability. The test must prove which side effects occurred and which did not.

### 21.5 Security tests

- deny-by-default policy;
- empty/malformed principal and correlation ID;
- tenant/organization/scope isolation;
- privilege separation for ordinary values, secrets, audit, profile, and backup operations;
- secret redaction across every output path;
- tampered authenticated snapshots and mismatched secret metadata;
- path traversal/symlink and private-directory boundary through the store/platform layer;
- import resource exhaustion and malformed encodings;
- policy/context TOCTOU;
- audit failure must withhold protected disclosure or abort pre-commit operations.

### 21.6 Stress and performance tests

Run long-lived multi-threaded read/write/resolve workloads with bounded memory, provider churn, profile operations, save/flush pressure, and watcher activity. Record throughput, latency distributions, lock contention, allocations, queue depth, and error rates. Verify invariants throughout the run.

### 21.7 Platform and packaging tests

Windows tests must cover the real DPAPI and private-path integration. Android tests must separately cover Java AndroidKeyStore behavior and native JNI Protect/Unprotect integration on supported API levels. Source parity checks are not device tests.

The installed consumer test must build outside the source tree using only the installed package. A host CTest run does not prove Android runtime behavior. Static source checks do not prove execution. Every report must state exactly which tests were actually run.

## 22. Acceptance criteria

The implementation is acceptable only when all applicable criteria below are demonstrated:

1. One authoritative state-transition protocol serves every mutation path.
2. State, schema, context, profile identity, provenance, and revisions remain coherent under concurrency.
3. Failed operations before publication leave the prior committed snapshot unchanged.
4. Consumer staging and rollback are deterministic and tested.
5. No external callback or I/O runs under the primary state lock.
6. Sensitive values cannot escape through ordinary reads, snapshots, events, audit, diagnostics, or exports.
7. Production authorization is fail-closed and bound to the correct tenant/context/resource.
8. Required audit durability is enforced before protected disclosure or commit.
9. Load and migration are versioned, validated, authenticated, and failure-atomic.
10. Save/Flush accurately report persisted revisions and preserve dirty state under concurrent writes.
11. Profile activation and backup restore use preview/transaction semantics and the common apply path.
12. Resolver results include valid provenance and cannot survive a schema/context revision mismatch.
13. Notifications are ordered, redacted, and dispatched outside locks with honest delivery guarantees.
14. All input, queue, storage, callback, and execution resources have documented bounds.
15. Unit, integration, concurrency, failure-recovery, security, stress, platform, and package-consumer tests cover the real contracts.
16. Public package consumers can use the service without private source-tree dependencies.
17. Documentation, test matrix, CMake registration, and actual behavior agree.
18. No claim of production readiness is made until platform-specific runtime evidence exists.

## 23. Required implementation organization

Keep `ConfigurationService.cpp` focused on orchestration. If its responsibilities become difficult to review or compile independently, extract cohesive implementation units without changing the public ownership model, for example:
- authorization and audit orchestration;
- secret access boundary;
- transaction commit protocol;
- profile lifecycle;
- load/migration;
- save/backup;
- resolver integration and diagnostics.

Extraction is not permission to create competing service state or parallel commit paths. Any extracted unit must be owned by the Configuration module, have a narrow internal interface, and preserve one service-level linearization point.

Avoid hidden global state, singleton service instances, static mutable caches, unbounded queues, detached threads, raw lifetime assumptions, and broad catch-all success fallbacks.

## 24. Documentation and change-control requirements

Every change to this translation unit that affects behavior must update the corresponding tests and, when relevant:
- public header documentation;
- `Documentation/TECHNICAL_CONTRACTS.md`;
- `Documentation/DECISIONS.md`;
- `Tests/TEST_MATRIX.md`;
- module `README.md`;
- package and platform integration checks.

A test source added to the repository is not active coverage until it is registered in `Tests/CMakeLists.txt` and classified in `Tests/TEST_MATRIX.md`. Archived legacy tests are historical references, not evidence for the modern API.

A code review must inspect the full affected call graph and verify that all mutation entry points converge on the same invariants. Do not claim that a requirement is implemented merely because this document describes it.

## 25. Relationship to adjacent components

- `ConfigurationService.hpp` defines the public API and state/collaborator ownership.
- `ConfigurationResolver.cpp` owns provider ordering, resolution, and provenance mechanics.
- `ConfigurationPath.cpp` owns canonical path parsing and validation.
- `ConfigurationValidator.cpp` owns schema-driven value validation.
- `ConfigurationApply.cpp` owns consumer dependency ordering and staged apply mechanics.
- `ConfigurationProfileStore.cpp` owns durable profile repository mechanics.
- `FileConfigurationStore.cpp` owns file format, authenticated persistence, atomic replacement, and filesystem recovery guarantees.
- `ConfigurationAudit.cpp` owns durable audit storage/query/export/retention.
- `ConfigurationBackupRepository.cpp` owns authenticated backup storage and restore previews.
- `ConfigurationMigration.hpp` and its implementation own migration-chain mechanics.
- platform secret protectors own cryptographic operations and platform key management.

The service coordinates these capabilities; it must not copy their algorithms or claim guarantees beyond the contracts they actually provide.

## 26. Final architectural rule

`ConfigurationService.cpp` must be the single, predictable control plane for configuration state—not a catch-all utility and not a second copy of every Configuration subsystem. Its quality is measured by the correctness of its boundaries: one state authority, one commit protocol, explicit revisions, fail-closed authorization, protected secrets, deterministic apply, durable persistence semantics, recoverable profiles/backups, ordered notifications, bounded resources, and tests that prove failure behavior as rigorously as success behavior.

**Production readiness is an evidence-based status.** It is earned only when the implementation, registered tests, platform integrations, package consumer, and operational diagnostics all demonstrate the guarantees claimed here.
