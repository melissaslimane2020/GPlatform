# ConfigurationTransaction.hpp — Transaction Contract and Design Specification

> **Document type:** normative design specification for the public transaction contract.
>
> **Scope:** this document defines what `ConfigurationTransaction.hpp` is required to guarantee as the transaction value object used by `ConfigurationService`. It is not a claim that every requirement below is already implemented. The implementation and test status must be established independently from source, build, and executed tests.

## 1. Purpose and architectural position

`ConfigurationTransaction` is the bounded, in-memory description of one proposed configuration mutation against one immutable base revision.

It is the unit-of-work boundary between callers that describe changes and `ConfigurationService`, which owns policy enforcement, schema validation, apply coordination, state publication, audit, events, and persistence lifecycle.

The transaction:

- captures the revision against which the caller formed its intent;
- stores a deterministic set of final per-key operations;
- owns the values staged by the caller until commit, rollback, or destruction;
- preserves the distinction between setting a null value and erasing a key;
- can be consumed successfully at most once;
- carries no authority to bypass service validation, authorization, or secret handling.

It is deliberately **not** a configuration database, a persistence session, a lock, a service handle, an apply coordinator, or an event publisher.

## 2. Ownership and dependency boundaries

The public header belongs to the Level 1 Foundation Configuration system:

`Levels/Level_1_Foundation/Configuration/include/GPlatform/Configuration/ConfigurationTransaction.hpp`

Its public dependency direction is intentionally narrow:

- `ConfigurationValue.hpp` supplies the supported value algebra;
- `ConfigurationSecretValue.hpp` supplies the secure-erasure boundary for owned temporary values;
- standard-library value/container facilities support storage and ownership.

The transaction must not depend on concrete file stores, DPAPI, Android Keystore/JNI, profile files, serializers, backup repositories, UI, Engine, Player, or higher-level systems. Those are service, store, platform, or consumer responsibilities.

The transaction must remain independent of a particular `ConfigurationService` implementation. If service ownership identity is needed to prevent cross-service commits, it must be represented by a small opaque token supplied by the service—not by retaining a raw service pointer or callback.

## 3. Core invariants

The following are normative invariants.

1. **One base:** every transaction is bound at creation to exactly one service snapshot revision and, where required, one service identity.
2. **Deterministic intent:** at most one final operation exists for each canonical configuration key.
3. **Last operation wins:** repeated Set/Erase calls for the same key replace the previous staged operation; replacement must securely dispose of the superseded owned value.
4. **Set-null differs from Erase:** a Set operation whose value is null is a real stored value; Erase removes the key.
5. **No partial service publication:** transaction mutation never changes live service state. Only the service's successful commit protocol may publish a new snapshot.
6. **Single successful consumption:** a successfully committed transaction cannot be committed again or mutated again.
7. **Retry after conflict is explicit:** a failed commit does not silently rebase or rewrite the transaction's base revision. The caller must create a new transaction from a fresh service snapshot and deliberately reapply intent.
8. **No authority escalation:** possessing a transaction does not grant Write, Erase, Apply, secret-write, or any other permission.
9. **Secret hygiene:** every value owned by the transaction is treated as potentially sensitive and is securely erased on replacement, destruction, and any explicit discard path.
10. **No hidden I/O:** transaction construction, Set, Erase, inspection, move, and destruction perform no file, network, platform-key, or service I/O.

## 4. Public data model

### 4.1 WriteOperation

The operation model has exactly two semantic kinds:

- `Set`: replace or create the key with one owned `ConfigurationValue`;
- `Erase`: remove the key if it exists.

A Set operation owns its value. An Erase operation carries no meaningful value payload; its value storage must remain the canonical empty/default value and must never be interpreted as a request to store null.

The operation kind must be explicit and exhaustively handled. Unknown or invalid enum values must be rejected at the service boundary rather than interpreted as Set or Erase by default.

Factory helpers such as `WriteOperation::Set(value)` and `WriteOperation::Erase()` should construct only valid states. The Erase factory must not retain a previous Set payload.

### 4.2 Key map

The transaction stores operations in an ordered associative container keyed by canonical configuration path strings. Ordering must be stable and independent of insertion order, so service validation, apply plans, diagnostics, and tests observe deterministic traversal.

Keys must be non-empty canonical paths. The transaction may perform cheap syntactic checks to reject obviously invalid keys, but `ConfigurationService` remains authoritative for `ConfigurationPath` parsing, schema membership, unknown-key policy, mutability, scope, and context-dependent validation.

Heterogeneous lookup should be retained where supported by the selected C++ standard; avoid needless temporary string allocation for lookup.

### 4.3 Base revision and service identity

The base revision is captured by `ConfigurationService::BeginTransaction()` from the same coherent state snapshot that the service uses to create the transaction. It must never be refreshed implicitly by Set, Erase, or Commit.

A revision alone is not globally unique: two independent services can both be at revision zero or revision N. The complete contract should therefore bind a transaction to an opaque owner identity (or equivalent unforgeable service-instance token) and reject a transaction submitted to a different service, even when revisions happen to match.

The identity token must not own the service, expose internals, or create a lifetime cycle. It exists only to establish origin.

## 5. Lifecycle and state machine

The transaction lifecycle is:

`Created -> Open -> Committed`

or

`Created -> Open -> Destroyed/Discarded`.

A failed service commit leaves the transaction uncommitted and preserves its original base revision and staged intent. This permits a caller to inspect or explicitly discard it, but it does not imply that retrying against a changed service revision will succeed.

A successful no-op commit is still a successful consumption: it is marked committed, but does not advance the service revision, emit change events, or trigger apply work.

After successful consumption:

- further Set/Erase calls must fail deterministically (prefer an explicit `ConfigurationResult<void>` API; if source compatibility requires void mutators, the contract must still prevent mutation and expose a diagnosable state);
- another Commit must return Conflict;
- the transaction must not become open again;
- destruction remains safe and idempotent.

A boolean flag alone is adequate only if every public mutation and service commit path consistently checks it. A richer internal state enum is preferable if future states such as discarded or moved-from need distinct diagnostics. Moved-from objects must always remain valid and destructible, but their usable state must be explicitly specified.

## 6. Mutation semantics

### 6.1 Set

Set replaces the final operation for a key with Set(value).

Required behavior:

- key ownership is unambiguous;
- value ownership is transferred or safely copied according to the declared API;
- any previous staged Set value is securely erased before it is released;
- replacing an Erase with Set restores the Set intent;
- the map contains exactly one final operation for that key;
- exceptions or allocation failures must not leave a half-updated operation or a dangling/partially erased map entry.

The implementation must define its exception guarantee. The preferred guarantee is strong: if staging the new operation fails, the transaction remains in a valid state and no unrelated operation is changed. Secret cleanup must still occur on every abandoned temporary.

### 6.2 Erase

Erase replaces any existing operation for the key with Erase.

Required behavior:

- replacing a previous Set securely erases its staged value;
- repeating Erase is idempotent at the transaction-description level;
- the transaction does not inspect live service state to decide whether the key exists;
- the service later decides whether the Erase is an effective change.

### 6.3 Repeated writes and ordering

For a key, the last staged operation is authoritative:

| Calls in order | Final intent |
|---|---|
| Set(A) | Set(A) |
| Set(A), Set(B) | Set(B) |
| Set(A), Erase | Erase |
| Erase, Set(B) | Set(B) |
| Erase, Erase | Erase |
| Set(null) | Set(null), not Erase |

Across different keys, traversal order is canonical map order, not call order. If callers need a user-visible audit of the original sequence of edits, that history belongs in a separate change-log abstraction; it must not be inferred from the final-write map.

## 7. Value ownership, copying, and secret erasure

Configuration values can contain strings, arrays, and nested objects. A transaction may temporarily own plaintext that will later be classified as sensitive by the schema. Therefore the safe default is to treat every staged value as secret-capable.

The required memory contract is:

- securely erase superseded values before releasing their storage;
- recursively erase nested strings in arrays and objects;
- erase all still-owned staged values during destruction;
- erase moved-from source state where the value type and allocator semantics make that meaningful;
- ensure all early-return and exception paths release owned secret-capable temporaries through RAII;
- never log, format, serialize, or include staged values in error messages;
- do not expose mutable references to the internal map or operation values.

The public inspection API should be read-only. A const view is acceptable only if it does not permit mutation through aliases and its lifetime is clearly bounded by the transaction. Prefer a narrow read-only accessor or visitor over exposing implementation storage as a permanent public contract.

**Copy policy:** the preferred transaction type is move-only. Copying a transaction duplicates potentially sensitive values and creates two independently committable descriptions of the same intent. If copying is retained for compatibility, it must be an explicit deep-copy operation with documented secret-memory consequences, and both copies must independently erase their owned values. A default compiler-generated copy must not accidentally become the security policy.

Move construction must transfer the staged operations and origin/base metadata without leaving the source able to commit the same intent. Move assignment should either be deleted or securely erase the destination's prior contents before taking ownership. Self-move must be safe.

Secure erasure is a best-effort memory hygiene boundary for storage still owned by this object. It cannot promise to erase copies previously made by callers, allocators, the operating system, crash dumps, or external libraries. Callers must avoid retaining plaintext copies.

## 8. Commit contract and service orchestration

`ConfigurationTransaction` does not implement Commit. `ConfigurationService::Commit(transaction)` is the sole authority that may consume it.

The service commit protocol must, in order, perform the relevant checks and work:

1. verify transaction state, owner identity, and base revision;
2. serialize competing commits using the service's commit coordination mechanism;
3. validate every key and operation kind;
4. enforce Principal/policy requirements, including Write versus Erase and Apply permission where configured;
5. enforce secret-specific authorization and reject ordinary writes to schema-classified sensitive paths;
6. enforce immutable and startup-only mutability rules;
7. construct a candidate snapshot without publishing it;
8. securely manage old/new sensitive values and expose only redacted public change sets;
9. validate the complete candidate against the current schema and context;
10. detect effective no-op transactions and consume them without revision advancement;
11. advance revision with checked overflow handling;
12. stage registered apply consumers in dependency order, with rollback on failure;
13. persist required pre-publication audit intent and fail closed if the required audit write fails;
14. re-check the base revision immediately before publication;
15. publish the candidate snapshot atomically under the service state lock;
16. mark the transaction committed only after publication succeeds;
17. commit the staged apply ticket through its non-throwing contract;
18. release service locks before dispatching watcher/event callbacks;
19. record completion outcomes and diagnostics without exposing secret values.

The exact service implementation may evolve, but it must preserve the externally observable atomicity and failure guarantees. A failure before publication leaves the live snapshot unchanged and must not mark the transaction committed. If an apply consumer has staged side effects, rollback must run in reverse staging order. A failure after publication cannot be represented as though publication never occurred; post-publication audit/notification failures require explicit diagnostics and recovery semantics.

The transaction itself must not call the store's Save/Flush method. The documented service contract distinguishes in-memory Commit from explicit Save/Flush persistence. A successful transaction commit therefore does not, by itself, mean the new revision is durable on disk.

## 9. Concurrency and thread-safety

A transaction is a mutable value object. Unless a stronger implementation is deliberately provided and tested, concurrent calls to Set, Erase, Writes, move, destruction, or Commit on the same instance are not thread-safe and require caller-side synchronization.

Different transactions may be created and mutated concurrently. The service serializes commits and uses optimistic revision checks to reject stale transactions. A stale transaction must not overwrite newer state or silently merge conflicting edits.

The contract must explicitly cover:

- two transactions created from the same revision;
- one commits before the other;
- service state changes between consumer preparation and final publication;
- transaction destruction while another thread is attempting to use it (caller misuse unless externally synchronized);
- service destruction while a transaction still exists (safe because the transaction must not retain a raw service pointer);
- submission to a different service instance;
- revision overflow.

A conflict is a normal concurrency outcome, not an automatic retry condition.

## 10. Error model

Service-level failures should use the existing `ConfigurationResult<void>` and `ConfigurationErrorCode` vocabulary. The transaction API should not invent a parallel error system.

At minimum, the observable error categories must distinguish:

- invalid/empty key or malformed operation;
- mutation after successful commit;
- duplicate consumption / already committed;
- stale base revision;
- wrong service origin;
- authorization or sensitive-value policy rejection;
- schema/validation rejection;
- immutable or startup-only mutation rejection;
- apply preparation/application failure;
- audit persistence failure;
- revision overflow.

Error messages and paths must never contain the plaintext of a staged value. Diagnostics may include a key path only where the existing security policy permits that disclosure.

## 11. API design expectations

The header should remain small and self-contained. It should expose only the types and operations callers need to describe a transaction.

The intended conceptual API is:

- an explicit operation-kind enum;
- an operation value type with valid Set and Erase factories;
- an origin/base-revision-bound transaction constructor controlled by the service;
- Set and Erase mutators with deterministic replacement semantics;
- read-only access to staged operations for the service;
- BaseRevision and committed/state inspection;
- move semantics and a destructor that securely erases owned staged values.

The service should be the only component able to create a transaction with a valid origin token or mark it committed. Access control (friendship or a private capability type) should enforce this boundary rather than relying on comments.

Avoid adding transaction-local schema, profile, filesystem, serializer, audit, authorization, or apply-consumer dependencies. Avoid public setters for base revision, origin identity, or committed state.

## 12. Compatibility and evolution

Changes to this header can affect source compatibility, ABI, installed consumers, and all code that includes `ConfigurationService.hpp`.

Before changing public signatures:

- search all repository call sites and tests;
- inspect installed-package consumer tests;
- preserve compatibility overloads only when they do not bypass the new contract;
- update examples and adapter call sites;
- update CMake/install/export rules only if public-header packaging actually requires it;
- keep legacy archived implementations out of active targets;
- document deprecation windows and migration paths.

A new origin token or move-only restriction is an API change and must be coordinated with all call sites rather than introduced as an isolated header edit.

## 13. Required verification matrix

Tests must exercise the actual public API and service integration, not merely assert that the header compiles.

### Unit tests — transaction value semantics

- construction captures the supplied base revision and origin;
- Set creates one operation;
- Erase creates one Erase operation with no stale value;
- repeated writes implement last-operation-wins;
- Set(null) differs from Erase;
- map traversal is deterministic;
- replacement erases the old nested value;
- destruction erases all owned nested strings;
- move construction and move assignment preserve single ownership;
- moved-from state is valid and cannot commit duplicated intent;
- mutation after commit is rejected;
- copy is unavailable or follows the explicitly documented deep-copy policy;
- allocation-failure injection preserves the documented exception guarantee.

### Service integration tests

- BeginTransaction captures one coherent current revision;
- successful commit publishes all writes together and advances revision once;
- successful no-op commit does not advance revision or notify watchers;
- stale transaction is rejected without changing state;
- a transaction from another service instance is rejected;
- validation failure publishes nothing;
- authorization failure publishes nothing;
- ordinary transaction cannot write a sensitive schema path;
- authorized secret write succeeds only through the service's secret path;
- immutable and startup-only constraints are enforced;
- apply consumer rejection rolls back staged consumers and leaves the snapshot unchanged;
- a conflict after consumer staging rolls back the staged apply ticket;
- audit intent failure prevents publication;
- revision overflow is rejected;
- committed transaction cannot be reused.

### Concurrency and stress tests

- many independent transactions contend from one base revision;
- only valid revision transitions publish;
- no lost updates occur when callers refresh and retry deliberately;
- Set/Erase replacement stress does not corrupt map state;
- repeated create/mutate/discard cycles do not leak owned buffers;
- race detection is run where the toolchain supports it.

### Security and failure tests

- nested string values are wiped on replacement and destruction;
- no secret appears in event payloads, diagnostics, error text, or public snapshots;
- invalid enum values and malformed keys are rejected;
- transaction origin cannot be forged through public API;
- exceptions during staging do not expose or strand secret values;
- service shutdown does not leave a transaction with a dangling service reference.

### Build and package tests

- public header compiles as a standalone include;
- supported compilers accept the selected language standard and warning policy;
- the Configuration library builds with the transaction implementation linked;
- installed-package consumer can include and use the public transaction API;
- no archived source is accidentally linked into the active target.

## 14. Acceptance criteria

The transaction contract is complete only when all of the following are true:

- its origin and base revision are trustworthy and immutable;
- its operation map is deterministic and has unambiguous Set/Erase semantics;
- value ownership and secure cleanup are correct on every exit path;
- committed and moved-from states cannot duplicate or mutate consumed intent;
- service commit remains the only route to live state publication;
- stale, unauthorized, invalid, or failed transactions never partially publish;
- concurrency and cross-service behavior are defined and tested;
- public-header, CMake, and installed-package behavior are verified;
- documentation, implementation, and tests describe the same contract.

Passing source inspection or compiling the header is not sufficient evidence for runtime atomicity, thread safety, secure erasure, or crash durability.

## 15. Relationship to adjacent Configuration components

| Component | Responsibility relative to the transaction |
|---|---|
| `ConfigurationService` | Creates transactions, authorizes and validates commits, coordinates apply, publishes revisions, and exposes explicit persistence operations. |
| `ConfigurationValue` | Defines the recursive typed value representation owned by staged Set operations. |
| `ConfigurationSecretValue` | Provides secure-erasure and authorized secret-disclosure boundaries; transaction staging must still treat all values as potentially sensitive. |
| `ConfigurationPath` | Defines canonical key syntax and path validation. |
| `ConfigurationSchema` / `ConfigurationValidator` | Define allowed keys, types, constraints, mutability, sensitivity, and complete-candidate validation. |
| `ConfigurationSnapshot` | Represents the immutable before/proposed state and revision used by the service commit protocol. |
| `ConfigurationApply` | Stages dependent runtime consumers and rolls them back if publication cannot proceed. |
| `ConfigurationAudit` / policy | Enforce authorization and record decisions without storing plaintext configuration values. |
| `ConfigurationStore` | Persists snapshots through explicit service Save/Flush operations; it is not called by the transaction object. |
| `ConfigurationRecovery` | Recovers persisted snapshots; it does not rebase an in-memory transaction. |
| Profiles / Migration / Resolver | Produce or resolve candidate values; their final state changes still pass through service-controlled transactional publication. |

## 16. Source and evidence boundary

This specification was prepared against the repository's `main` tree and the transaction-related public contracts, service commit path, apply coordinator, value/secret types, technical contracts, and test sources inspected for this task.

The source tree contains additional Configuration implementation, documentation, fixtures, tests, platform bridges, and archived legacy files. Their presence in the tree is not evidence that every file was individually reviewed or that every test was executed. Do not describe this document as proof of complete repository-wide file-by-file review, a successful build, or runtime verification.

The README is a normative target-state contract. Any implementation gap discovered later must be recorded as a gap between this contract and the code—not silently weakened by editing the contract to match an incomplete implementation.
