# ConfigurationTransaction.cpp — Architectural and Engineering Specification

**Target source:** `Levels/Level_1_Foundation/Configuration/src/Transactions/ConfigurationTransaction.cpp`  
**Module:** `Levels/Level_1_Foundation/Configuration`  
**Namespace:** `GPlatform::Configuration`  
**Layer:** Level 1 — Foundation / Configuration / Transactions  
**Public contract:** `include/GPlatform/Configuration/ConfigurationTransaction.hpp`  
**Primary coordinator:** `src/Core/ConfigurationService.cpp`  
**Snapshot model:** `include/GPlatform/Configuration/ConfigurationSnapshot.hpp`

> **Normative intent.** This document specifies the required end-state contract, invariants, lifecycle, failure behavior, security boundaries, integration requirements, and verification standard for configuration transactions. It describes what the component must become; it is not a claim that every requirement is implemented or tested today. A requirement is complete only when production code, integration, and executable tests prove it.

---

## 1. Mission

`ConfigurationTransaction` is the isolated, single-use staging object through which a caller expresses an intended set of configuration mutations against one known service state.

Its responsibility is deliberately narrow:

1. Capture the revision (and, in the complete design, the relevant service/context identity) against which the caller began its work.
2. Own a deterministic write set of `Set` and `Erase` operations.
3. Keep staged values isolated from the live configuration snapshot.
4. Preserve the caller's intent until the service accepts or rejects the transaction.
5. Provide a clear, single-use lifecycle and safe disposal of staged data, including sensitive temporary values.
6. Hand the complete write set to `ConfigurationService` for validation, authorization, conflict detection, application coordination, publication, audit, and event delivery.

The transaction is not a second configuration service. It is not a persistence engine, schema validator, authorization provider, profile resolver, event bus, backup manager, or platform abstraction.

The central invariant is:

**A transaction may describe a proposed change, but only the owning ConfigurationService may decide whether that change is valid, authorized, conflict-free, applicable, and committed.**

## 2. Architectural position

The intended write path is:

```text
Caller / editor / runtime adapter
          |
          v
ConfigurationService::BeginTransaction()
          |
          +---- captures base revision and service context
          |
          v
ConfigurationTransaction
  - private staged write set
  - Set / Erase intent
  - no access to live state
  - no I/O or callbacks
          |
          v
ConfigurationService::Commit(transaction[, principal])
  - single-use and ownership checks
  - optimistic concurrency check
  - path and schema validation
  - authorization per operation and resource
  - sensitive-value API boundary
  - mutability and context rules
  - candidate snapshot construction
          |
          v
ConfigurationApplyCoordinator
  - dependency ordering
  - Prepare / Apply
  - rollback on failure
          |
          v
Audit intent durability
          |
          v
Atomic in-memory snapshot publication
  - revision advances exactly once
  - dirty/persisted revision state updated
          |
          v
Apply ticket finalization
          |
          v
Post-commit watcher / EventBus notification
          |
          v
Explicit Save() / Flush() when durable storage is required
```

The read path and persistence path are separate. A transaction is created from the service's current in-memory revision. It does not load a file, write a file, create a backup, or recover a damaged store.

## 3. Ownership boundaries

| Concern | Owner |
|---|---|
| Staged `Set` / `Erase` intent | `ConfigurationTransaction` |
| Base revision capture and service identity | `ConfigurationService::BeginTransaction` |
| Commit serialization and snapshot publication | `ConfigurationService` |
| Optimistic conflict detection | `ConfigurationService` |
| Path grammar and canonical key identity | `ConfigurationPath` and service boundary |
| Schema, context, constraints, and value validation | `ConfigurationSchema` / `ConfigurationValidator` |
| Principal, permissions, and policy decisions | Configuration authorization / policy components |
| Sensitive-value classification and disclosure | Schema, service, and secret APIs |
| Temporary staged-value cleanup | Transaction ownership and secret-value wiping utility |
| Apply dependency graph and prepare/apply/rollback | `ConfigurationApplyCoordinator` |
| Audit intent and outcome | Configuration audit subsystem |
| In-memory revision and dirty state | `ConfigurationService` |
| Durable save, atomic replacement, integrity, and backups | `ConfigurationStore`, file store, backup, and recovery components |
| Watchers and EventBus delivery | Service event boundary / host integration |

No transaction helper may become a second owner of a responsibility in this table. In particular, transaction code must not call a store directly, mutate the service snapshot, publish events, or invoke apply consumers itself.

## 4. Public contract and source-file responsibility

The public header should expose only the stable transaction vocabulary and the minimum state required by callers and the service. Implementation details, cleanup helpers, and internal lifecycle machinery should remain private.

The current public shape includes:

- `WriteOperation::Kind::Set` and `WriteOperation::Kind::Erase`.
- A `ConfigurationValue` owned by each write operation.
- A base revision.
- A committed-state query and a service-controlled committed transition.
- `Set`, `Erase`, and read-only access to the staged write set.

The required long-term API properties are:

- The transaction is move-only. Copying it must be prohibited so that secret-bearing staged values are not silently duplicated and so that two objects cannot independently claim the same single-use transaction.
- Moving transfers the complete staged write set and lifecycle state. The moved-from object becomes inert and safe to destroy.
- The transaction has an explicit, documented lifecycle. A boolean may be retained as a compact representation only if it cannot confuse open, committing, committed, aborted, and conflicted states.
- The service is the only authority allowed to mark a transaction committed.
- The caller cannot forge a base revision or change the captured owner/context after construction.
- Read access to the write set is const and does not expose mutable references to internal values.
- No raw pointer, reference, iterator, or view into the write set may outlive the transaction.
- All expected errors use the module's `ConfigurationResult` / `ConfigurationError` model at the service boundary. The transaction's local staging methods may remain non-failing only for operations that genuinely require no validation or allocation-sensitive policy decision.
- Public declarations remain independent of filesystem, platform cryptography, EventBus, and UI headers.

### 4.1 Translation-unit ownership

This source file is part of the `GPlatformConfiguration` target and must be compiled exactly once. It should own any non-template, non-trivial transaction implementation that is deliberately moved out of the public header, including lifecycle transitions, move operations, write-set replacement, and secure cleanup helpers.

Do not keep a second implementation in the header and source. Do not add service commit orchestration here merely to make the translation unit appear substantial. Header-only definitions are acceptable only where they are intentionally small, inline, and part of the stable public contract.

The module CMake source list must continue to include:

`src/Transactions/ConfigurationTransaction.cpp`

Any implementation split or API change must update the public header, this source, CMake, package-consumer coverage, and the relevant tests together.

## 5. Transaction identity and captured state

A transaction must be associated with the exact service instance and logical state from which it was opened.

At minimum, the captured base revision is immutable after creation. The complete design should also bind the transaction to a non-reusable service identity and a context/schema generation where those can change independently of the state revision.

Required invariants:

1. `BeginTransaction()` captures a consistent base revision while holding the service's state synchronization.
2. The revision must be the revision of the snapshot against which all staged operations are interpreted.
3. A transaction created by one service instance cannot be committed through another service instance, even if their numeric revisions happen to match.
4. A transaction must not silently cross a tenant, organization, project, user, environment, or other context boundary.
5. A schema or context change that invalidates the transaction's assumptions must produce a conflict or a deliberate, documented revalidation path.
6. Revision arithmetic must be checked. Overflow must fail without publishing state or wrapping to an earlier revision.
7. A transaction must not be silently refreshed to the latest revision at commit time. That would erase the concurrency contract and could overwrite changes the caller never observed.

If the implementation intentionally retains only a global base-revision check, it must remain strict: any intervening committed revision conflicts, even if the changed keys are disjoint. Per-key conflict detection is a separate future design and must not be introduced implicitly.

## 6. Write-set semantics

The write set is a deterministic mapping from canonical configuration key to one final operation.

### 6.1 Set

A `Set(key, value)` operation stages the caller's intended value. It must:

- Own the value independently of the caller's temporary object.
- Preserve the exact `ConfigurationValue` alternative; it must not coerce types.
- Replace an earlier staged operation for the same canonical key.
- Securely dispose of the superseded staged value before releasing it when that value may contain sensitive material.
- Avoid changing the live service state.
- Avoid performing persistence, apply callbacks, event publication, or authorization itself.

### 6.2 Erase

An `Erase(key)` operation stages removal of the key. It must:

- Replace an earlier staged operation for the same key.
- Dispose of any superseded staged value safely.
- Remain distinguishable from setting a key to null.
- Avoid changing the live service state until the service accepts the complete transaction.

### 6.3 Duplicate keys and deterministic intent

For repeated operations on the same canonical key, the transaction must define one unambiguous rule. The intended rule is last operation wins:

- Set then Set: the second value is staged.
- Set then Erase: the final intent is Erase.
- Erase then Set: the final intent is Set.
- Repeated Erase: one final Erase remains.

The write set must have stable key ordering for deterministic validation, audit ordering, diagnostics, and tests. It must not rely on unordered-container iteration.

Key canonicalization must be consistent with `ConfigurationPath`. Two textual paths that refer to the same logical key must not bypass duplicate detection or authorization by being represented differently. The transaction may preserve the supplied string until commit, but the service must parse and validate every key before accepting it.

### 6.4 No-op writes

The transaction records intent; the service determines whether the operation changes the effective snapshot.

- Setting an existing key to an equal value is a no-op.
- Erasing a missing key is a no-op.
- A transaction with no effective value or metadata change may succeed without advancing the configuration revision.
- A no-op transaction must still obey single-use semantics once the service has accepted it.
- A no-op must not emit a misleading change event or invoke unnecessary apply consumers.

Equality must be the value model's defined equality, not string formatting or serialized-byte heuristics.

## 7. Lifecycle and state machine

The complete lifecycle must be explicit and deterministic:

| State | Meaning | Permitted operations |
|---|---|---|
| Open | Accepts staged operations | Set, Erase, inspect, Abort, Commit |
| Committing | Service is evaluating the transaction | No caller mutation or second commit |
| Committed | Service accepted and published the transaction | Inspect immutable outcome only |
| Aborted | Caller discarded the staged intent | Destruction / diagnostics only |
| Conflicted | Base state no longer matches | Explicit new transaction required |
| Failed | Validation, authorization, apply, audit, or other commit stage rejected it | Inspect safe error; create a new transaction |

The exact internal representation may differ, but externally observable behavior must match these rules.

- A committed transaction cannot be committed again.
- A conflicted transaction cannot be silently rebased and retried.
- An aborted transaction cannot be reopened.
- Destruction of an open transaction is equivalent to discarding its uncommitted intent.
- A failed transaction does not partially publish a write set.
- A failed transaction's staged data remains owned until safely destroyed or explicitly cleared; it must not be leaked into a later transaction.
- State transitions must be exception-safe.
- The transaction must not invoke arbitrary user callbacks during destruction.

The service must claim the transaction for commit before reading its write set, so concurrent callers cannot race two commits against the same object. The transaction object itself is not a general-purpose concurrently mutable container. Concurrent Set/Erase and Commit on the same transaction must either be rejected by a documented synchronization mechanism or explicitly unsupported and tested as such.

## 8. Commit protocol — service-owned atomicity

The transaction source does not implement the commit protocol. It supplies a stable staged write set to `ConfigurationService::Commit`. The service must provide the following ordered guarantees.

### 8.1 Admission and conflict checks

1. Reject an already committed, aborted, failed, or currently committing transaction.
2. Verify service identity and captured context/schema generation.
3. Compare the transaction's base revision with the current service revision.
4. Reject stale transactions with `ConfigurationErrorCode::Conflict`.
5. Reject revision overflow before constructing or publishing a new revision.
6. Never partially apply the write set while validating individual operations.

### 8.2 Per-operation authorization

Authorization is evaluated for every affected key, not merely once for the transaction as a whole.

- Set requires the appropriate write permission.
- Erase requires the appropriate erase permission.
- Applying the resulting configuration requires apply permission where policy requires it.
- Principal-aware production operation requires a valid principal, trusted subject, correlation identifier, and configured policy.
- Missing policy, missing principal, malformed identity, or policy failure must fail closed.
- Authorization must be evaluated against the active context and exact canonical resource.
- A caller cannot use a transaction created through a legacy API to bypass principal-aware policy.
- Sensitive keys must use the dedicated authorized secret operations. A generic transaction must not become a back door for secret writes or erasure.

Authorization decisions and audit records must never include plaintext secret values.

### 8.3 Candidate snapshot construction

The service creates a private candidate from the current snapshot and applies every staged operation to that candidate.

The candidate must:

- Preserve unrelated keys and snapshot metadata.
- Apply Set and Erase exactly once per final key operation.
- Update value-source metadata consistently.
- Preserve explicit secret-key metadata and other security-relevant metadata.
- Enforce immutable and startup-only rules.
- Validate the complete resulting object, not only each incoming value in isolation.
- Validate cross-key constraints and the active context.
- Avoid exposing candidate references to callers or apply consumers.
- Be discarded in full if any operation fails.

No live snapshot field may be modified while the candidate is being prepared.

### 8.4 Apply preparation and rollback

Before publishing the candidate, the service coordinates the registered apply consumers using the change set.

Required behavior:

- Consumers are ordered by declared dependencies.
- Missing dependencies and cycles reject the transaction.
- Consumers receive redacted snapshots for sensitive values.
- Prepare and Apply failures reject the transaction.
- Already staged consumers are rolled back in reverse order.
- The consumer that failed after partial preparation/application is also rolled back when its contract requires cleanup.
- Rollback must be best-effort, reverse ordered, observable in diagnostics, and must not replace the original failure reason.
- A consumer must not retain references into temporary candidate objects after its callback returns.
- Deadlines are cooperative unless the consumer runs in an independently stoppable executor. The system must not claim that a synchronous callback can be forcibly interrupted.

The service must retain the apply ticket until the state publication decision is complete. It must finalize the ticket only after the service has crossed its commit point.

### 8.5 Audit before publication

Where policy or production mode requires durable audit, the service must persist the authorization/intent record before making the new snapshot visible.

If required audit persistence fails:

- Reject the transaction.
- Keep the previous live snapshot and revision.
- Roll back staged apply work.
- Do not publish success events.
- Return a safe I/O/security error.
- Do not leak the values in audit records.

An intent record may remain in the audit history when a later stage fails. The audit schema must distinguish pending/allowed intent from successful commit so that an abandoned intent is never misreported as a completed mutation.

### 8.6 Publication point

The commit point is the service's atomic publication of the complete candidate snapshot under its synchronization contract.

At that point:

- All write-set changes become visible together.
- The revision advances exactly once for an effective transaction.
- The transaction becomes committed exactly once.
- The service marks its in-memory state dirty when persistence is required.
- The active profile and source metadata are published consistently with values.
- No observer can see a partially updated mixture of old and new keys.

The service must not mark the transaction committed before publication succeeds.

### 8.7 Finalization and notifications

After publication:

1. Finalize the apply ticket using its non-failing commit contract.
2. Record the successful audit outcome.
3. Release service serialization/state locks.
4. Dispatch watcher and EventBus notifications outside internal state locks.
5. Include the committed revision and operation metadata.
6. Redact sensitive old/new values and all sensitive payloads.
7. Preserve deterministic event order.
8. Record dispatch failures as delivery/diagnostic failures; do not roll back an already published in-memory revision merely because an observer failed.

Event delivery is not the transaction's commit point. A subscriber failure must not make the service claim that the already-published snapshot was never committed.

## 9. Commit is not durable persistence

This distinction is mandatory and must be explicit in API documentation:

**A successful ConfigurationTransaction commit means that the ConfigurationService accepted and published the new in-memory configuration state and completed its apply contract. It does not, by itself, prove that the state is durable on disk.**

The current service API separates:

- `Commit(transaction)`: validate, coordinate apply, and publish in-memory state.
- `Save()` / `Flush()`: persist a captured service revision through the configured store.

The transaction implementation must not:

- Open or write configuration files.
- Create temporary files or backups.
- Perform fsync / FlushFileBuffers.
- Select a recovery candidate.
- Encrypt or authenticate a persisted snapshot.
- Claim crash durability from an in-memory commit.

The store owns atomic persistence, and the recovery subsystem owns restoration. The service must expose dirty and persisted revision information so callers can distinguish accepted in-memory state from durable state.

If a future product requirement needs a durable transaction spanning memory, apply consumers, and disk, it requires a separately designed protocol with a recoverable journal/outbox or equivalent. It must not be smuggled into the meaning of the existing Commit operation.

## 10. Sensitive data and memory hygiene

A transaction can temporarily own values that later prove sensitive according to the schema. The transaction must therefore treat staged values as potentially sensitive by default for cleanup purposes.

Required rules:

- Wipe superseded staged values before replacement.
- Wipe all owned staged values on destruction, abort, and terminal cleanup.
- Recursively wipe strings and nested arrays/objects using the module's secure erase facility.
- Do not log or format staged values.
- Do not include values in exceptions, error messages, audit, or diagnostic output.
- Do not expose mutable references to staged values.
- Do not serialize a transaction's write set for debugging or telemetry.
- Do not retain copies after commit longer than required for the commit boundary.
- Ensure move operations clear the moved-from logical state and do not leave two owners of the same secret material.
- Do not claim guaranteed erasure of allocator, compiler, caller, or library copies that are outside the transaction's ownership.

A transaction's generic Set/Erase methods are not secret authorization APIs. Schema sensitivity is enforced by the service at commit, and sensitive values must enter through the dedicated service operations and policy path.

## 11. Error model and failure atomicity

The service must preserve meaningful failure categories rather than converting every failure into a generic error.

| Condition | Expected result |
|---|---|
| Empty or malformed key path | InvalidPath |
| Stale base revision / service identity mismatch | Conflict |
| Transaction already consumed | Conflict |
| Unauthorized Set / Erase / Apply | Security |
| Generic write to a sensitive key | Security |
| Schema or cross-setting violation | ValidationFailed |
| Immutable or startup-only violation | Security or Conflict according to the declared rule |
| Apply dependency missing or cyclic | ValidationFailed |
| Consumer Prepare / Apply rejection | ValidationFailed or the declared apply error |
| Required audit sink unavailable | Io / Security |
| Revision overflow | InvalidArgument |
| Allocation or unexpected internal failure | Safe failure; no partial publication |
| Store write failure during later Save / Flush | Store-owned Io failure; transaction remains an in-memory commit |

Failure atomicity means:

- The live snapshot remains unchanged for every failure before publication.
- The revision remains unchanged for every rejected transaction.
- Staged apply consumers are rolled back as required.
- No success event is emitted for a rejected transaction.
- No partially applied write set is visible.
- The caller receives a stable error code and safe resource path where permitted.
- Diagnostics contain operation identifiers and failure stage, not secret contents.

## 12. Concurrency and thread-safety contract

The service must serialize commits so two transactions cannot publish against the same base revision concurrently.

Required behavior:

- Independent transactions may be staged concurrently.
- A transaction's own write set is not concurrently mutable unless explicit internal synchronization is added.
- Two transactions begun at the same revision cannot both publish if the first advances the revision and the second uses strict optimistic concurrency.
- The losing transaction returns Conflict and leaves the service unchanged.
- No lost update is permitted.
- The service must not hold its primary state mutex while invoking arbitrary watcher, EventBus, or consumer callbacks.
- Apply consumers must receive stable immutable change-set data.
- Transaction destruction must be safe after commit, abort, failure, or move.
- No global mutable scratch buffer or static shared write set is permitted.

The transaction class does not itself make the service thread-safe. Its own object-level thread-safety contract must be documented separately from service-level commit serialization.

## 13. Integration contracts

### 13.1 ConfigurationService

The service is the sole commit authority. It must own:

- BeginTransaction revision capture.
- Transaction ownership checks.
- Commit serialization.
- Schema/context validation.
- Authorization and sensitive-operation gating.
- Candidate snapshot construction.
- Apply staging and rollback.
- Audit and publication.
- Dirty/persisted revision tracking.

The transaction must not include a back pointer to mutable service internals or directly modify `ConfigurationService::state_`.

### 13.2 ConfigurationSnapshot

A transaction changes configuration values and the associated source metadata through the service. It does not own the complete snapshot and must not independently update:

- Snapshot revision.
- Format version.
- Active profile.
- Secret-key metadata.
- Integrity/authentication upgrade flags.
- Secret rotation metadata.

Those fields belong to the service/store lifecycle. The service must preserve or deliberately update them when building the candidate.

### 13.3 ConfigurationSchema and Validator

The write set is not proof of validity. The complete candidate must pass:

- Key grammar and canonical path checks.
- Required/unknown key rules.
- Type and allowed-value rules.
- Numeric/string/container bounds.
- Nested object/array rules.
- Cross-key constraints.
- Platform/environment/application/feature context.
- Sensitivity and mutability policy.
- Production contract checks.

Validation must occur before publication. Invalid values must not be silently coerced, dropped, or replaced by defaults to force a successful commit.

### 13.4 Authorization and audit

Every mutation must be attributable to a principal when policy mode requires it. A transaction containing several keys must not receive broader authority merely because one key was authorized.

Audit records must be value-free and include only the metadata necessary to explain the decision: principal, operation, canonical resource, timestamp, result, reason, correlation identifier, and relevant revision.

### 13.5 Apply consumers and events

Apply consumers receive a change set, not a mutable transaction. Event publication occurs after the in-memory commit point and outside internal locks. Sensitive values remain redacted in before/after snapshots, event payloads, and diagnostics.

### 13.6 Store, save, backup, and recovery

The transaction does not replace the file store's atomic save contract. A successful commit sets the service dirty state; a later successful save advances the persisted revision. Recovery must never infer that a transaction was durable merely because its in-memory commit returned success.

## 14. Performance and allocation expectations

Correctness and bounded behavior take priority over micro-optimization.

- Use an ordered map or another explicitly deterministic structure for the write set.
- Avoid copying values unnecessarily, especially nested values and sensitive material.
- Use move operations when ownership transfer is intended.
- Keep mutation complexity predictable; map insertion/replacement is logarithmic in the number of staged keys.
- Do not allocate based on untrusted container sizes without bounds at the service/value layer.
- Avoid serializing values to compare them.
- Do not add a transaction-wide cache of schema, policy, or service state that can become stale.
- Do not use process-global state.
- Measure allocation and commit latency before making performance claims.

## 15. Required verification strategy

Tests must prove the real transaction and service behavior. A test file existing is not proof that it is built or executed. Every new test source must be registered in `Tests/CMakeLists.txt` and classified in `Tests/TEST_MATRIX.md`.

### 15.1 Unit tests — transaction value semantics

- Empty transaction has an empty write set and a stable base revision.
- Set inserts one operation.
- Erase inserts one Erase operation distinct from null Set.
- Set then Set keeps only the last value.
- Set then Erase leaves Erase.
- Erase then Set leaves Set.
- Repeated Erase remains deterministic.
- Different keys remain independently staged.
- Replacing a staged value securely clears the old owned value.
- Destruction and Abort clear all staged values.
- Move construction and move assignment transfer ownership and leave the source inert.
- Copy construction and copy assignment are rejected at compile time if the type is move-only.
- The service alone can transition the transaction to committed.
- A transaction cannot be committed twice.
- A moved-from, aborted, or otherwise terminal transaction cannot be committed.

### 15.2 Service integration tests — commit protocol

- BeginTransaction captures the exact current revision.
- A valid single-key Set commits and advances revision once.
- A multi-key transaction publishes all changes together.
- Erase removes a present key and updates source metadata.
- Erase of a missing key is a no-op.
- Setting an equal value is a no-op.
- A stale transaction returns Conflict.
- A transaction from a different service instance is rejected.
- A context/schema generation change invalidates the transaction where required.
- Revision overflow fails without publication.
- The full candidate is validated, including cross-key constraints.
- Immutable and startup-only rules are enforced.
- A rejected operation leaves every key and the revision unchanged.
- A successful transaction marks the service dirty.
- Commit does not claim that the file store has persisted the new revision.

### 15.3 Authorization and secret security tests

- Every key in a multi-key transaction is independently authorized.
- Set and Erase use their distinct permissions.
- Apply permission is enforced.
- Missing principal or policy fails closed in production mode.
- Empty subject or correlation identifier is rejected.
- Generic transaction writes to sensitive keys are rejected.
- Sensitive Set/Erase only succeed through the dedicated authorized service path.
- Secret values are redacted from apply change sets, events, audit, and diagnostics.
- No staged secret appears in error messages.
- Superseded, moved-from, aborted, failed, and destroyed staged secret values are wiped to the extent owned by the transaction.
- An audit persistence failure prevents publication and secret disclosure.

### 15.4 Apply and failure-recovery tests

- Consumers execute in dependency order.
- Missing dependency and cyclic dependency reject the commit.
- Prepare failure rolls back all previously staged consumers.
- Apply failure rolls back the failing consumer and earlier staged consumers according to contract.
- Rollback order is reverse dependency order.
- Candidate state is not published after apply failure.
- Required audit failure leaves state unchanged.
- A conflict detected before publication leaves state unchanged.
- A failure after a consumer has staged work cannot leak that staged state.
- Watcher/EventBus dispatch happens only after publication and outside the service state lock.
- Observer failure is reported without pretending that an already-published revision was rolled back.

### 15.5 Concurrency and stress tests

- Many independent transactions can be staged concurrently.
- Multiple transactions begun from one revision produce at most one successful effective commit under strict revision conflict semantics.
- No lost updates occur.
- Repeated contention produces only defined success/conflict outcomes.
- Large write sets remain deterministic.
- Repeated Set/Erase replacement does not leak owned values.
- Concurrent service reads never observe a partially published multi-key transaction.
- ThreadSanitizer or the supported platform equivalent reports no transaction/service data race in the tested paths.

### 15.6 Persistence boundary tests

- Commit advances the in-memory revision and dirty state only.
- Save/Flush persists the captured revision through the store.
- PersistedRevision changes only after successful store completion.
- Save failure does not rewrite transaction history as a failed in-memory commit.
- Recovery restores a previously durable snapshot, not an unpersisted in-memory transaction.
- Crash/failure injection belongs to store/recovery tests and must verify their contract independently of transaction unit tests.

### 15.7 Test reporting discipline

Report separately whether each test source is present, registered, built, executed, and passed. State the actual compiler, platform, and test runner. Do not claim sanitizer, stress, race, crash-recovery, Windows, or Android execution without evidence from those runs.

## 16. Build, packaging, and compatibility

- The module remains C++20.
- `ConfigurationTransaction.cpp` is compiled exactly once into `GPlatformConfiguration`.
- The public header remains installed by the module's include installation rule.
- The installed-package consumer must compile and link against the exported `GPlatform::Configuration` target.
- No new third-party dependency is required for the transaction value object.
- Preserve the module's declared Windows and Android platform support policy.
- If the public transaction type changes, update downstream consumers and compatibility tests in the same change.
- Do not reintroduce archived legacy transaction APIs into active targets without an explicit migration and test-matrix update.
- A documentation-only change must not trigger or dispatch repository workflows.

## 17. Acceptance criteria

The transaction component is ready only when all applicable criteria are true:

- [ ] Transaction has a precise, documented, single-use lifecycle.
- [ ] Transaction identity is bound to its originating service and captured state.
- [ ] Base revision is immutable and conflict detection is deterministic.
- [ ] The write set is deterministic and has explicit duplicate-key semantics.
- [ ] Set and Erase remain distinct from null and missing values.
- [ ] Transaction is move-only or otherwise proves safe unique ownership of staged sensitive values.
- [ ] Staged values are isolated from live service state.
- [ ] Superseded, aborted, moved-from, and destroyed staged values are cleaned safely.
- [ ] Only ConfigurationService can authorize and commit the write set.
- [ ] Every operation is validated and authorized at the correct boundary.
- [ ] Sensitive values cannot bypass dedicated secret APIs.
- [ ] Candidate snapshot publication is all-or-nothing.
- [ ] Apply consumers are dependency-ordered and rolled back on pre-commit failure.
- [ ] Required audit intent is durable before publication.
- [ ] Revision advances exactly once for an effective commit.
- [ ] Notifications occur after publication and outside internal locks.
- [ ] Commit is clearly distinguished from durable Save/Flush.
- [ ] Unit, integration, security, concurrency, stress, and failure tests are active and meaningful.
- [ ] CMake and installed-package integration are verified.
- [ ] Reports distinguish source presence, build, execution, and pass status.

A checked box requires implementation evidence and corresponding tests or justified architectural proof. This checklist is a target contract, not a statement of current completion.

## 18. Non-goals

The transaction component must not:

- Persist files or create backups.
- Perform atomic file replacement or filesystem synchronization.
- Encrypt, decrypt, authenticate, or rotate persisted secrets.
- Choose recovery candidates or repair damaged files.
- Resolve provider layers or profile precedence.
- Define schema rules or silently normalize invalid values.
- Construct principals or make policy decisions.
- Invoke EventBus or watcher callbacks directly.
- Own apply-consumer registration or dependency ordering.
- Expose mutable service snapshots.
- Implement distributed synchronization or cross-process locking.
- Claim crash durability from an in-memory commit.

These responsibilities remain with their designated Configuration components.

## 19. Repository integration notes (observational, non-normative)

The following observations were confirmed from the current `main` source during preparation of this specification:

- `ConfigurationTransaction.hpp` currently declares `Set`, `Erase`, `Writes`, `BaseRevision`, `Committed`, and `MarkCommitted`; the write set is an ordered map.
- The current transaction destructor and replacement paths call `ConfigurationSecretValue::SecureErase` on staged operation values.
- The current translation unit contains an include and a compile-time type anchor; the mutation methods are currently inline in the public header.
- `ConfigurationService::CommitInternal` currently performs a strict base-revision comparison, constructs a candidate snapshot, validates it, stages apply consumers, records audit intent, publishes the candidate, marks the transaction committed, finalizes the apply ticket, and dispatches events after releasing the service serialization lock.
- The current service API explicitly separates in-memory Commit from `Save()` / `Flush()` persistence.
- `ConfigurationSnapshot` carries revision, format version, active profile, value-source metadata, secret-key metadata, and migration/upgrade flags.
- `ConfigurationApply.cpp` owns dependency ordering and the apply ticket's rollback/commit behavior.
- `Configuration/CMakeLists.txt` already lists this translation unit in `GPlatformConfiguration`.
- `Documentation/TECHNICAL_CONTRACTS.md` and `Tests/TEST_MATRIX.md` define broader module-level contract and active-test reporting rules.

These notes are a bounded source inspection, not an exhaustive audit of every file in the repository and not proof that the target-state requirements above are implemented. The repository contains additional components and tests that must be inspected when implementing or certifying any specific requirement.

When implementation and this specification differ, record the gap, implement it in the component that owns the responsibility, and add an executable test. Never treat this document itself as evidence of completion.
