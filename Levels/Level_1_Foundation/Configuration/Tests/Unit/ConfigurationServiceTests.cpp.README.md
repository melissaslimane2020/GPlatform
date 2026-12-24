# ConfigurationServiceTests.cpp — Normative Test Specification

> **Status of this document:** normative engineering specification. It defines what `ConfigurationServiceTests.cpp` is required to prove. It is not a claim that every requirement below is implemented, that every test has passed, or that a particular platform has been validated.
>
> **Target source:** `Tests/Unit/ConfigurationServiceTests.cpp`  
> **Owning module:** `Levels/Level_1_Foundation/Configuration`  
> **CTest target:** `GPlatformConfigurationTests`  
> **Public library target:** `GPlatform::Configuration`

## 1. Purpose

`ConfigurationServiceTests.cpp` is the principal service-level unit/integration test for the modern Configuration module. It must prove that the public `ConfigurationService` contract remains coherent when schema, snapshots, transactions, providers, profiles, persistence, recovery, apply consumers, watchers, diagnostics, and lifecycle operations interact.

The test is not a collection of happy-path smoke checks. It must establish observable invariants across successful operations, rejected operations, concurrent operations, persistence boundaries, and recovery boundaries. A test passes only when an assertion would fail for a meaningful regression in the behavior it names.

The file should answer these questions with executable evidence:

1. Does the service publish only valid, internally consistent configuration state?
2. Are revisions, transactions, snapshots, provenance, and dirty/persisted state coherent?
3. Do schema, context, provider layers, and profile activation resolve values deterministically?
4. Are writes, erases, loads, migrations, and profile activations atomic from the observer's perspective?
5. Are callbacks dispatched outside service locks and isolated from callback exceptions?
6. Do apply consumers prepare, commit, and roll back in the required dependency order?
7. Does persistence preserve committed generations across concurrent writers, interrupted saves, corruption, and injected I/O failures?
8. Does recovery choose only validated candidates and report rejected candidates without silently accepting damaged data?
9. Are secret values, authorization boundaries, and diagnostic surfaces handled without accidental disclosure?
10. Do all public lifecycle operations fail explicitly and leave the last committed state intact when a precondition or dependency fails?

This file validates the service contract and the interactions that belong to it. It must not duplicate specialized test suites merely to inflate coverage; the ownership boundaries in Section 14 are mandatory.

## 2. Scope and ownership

### 2.1 In scope

The service test owns behavioral contracts that cross the public service boundary:

- rule definition, defaults, and schema publication;
- typed reads and writes, explicit null values, and erase semantics;
- transaction creation, validation, commit, stale detection, reuse rejection, and revision handling;
- immutable snapshots and value-source provenance;
- context changes and context-sensitive resolution;
- provider registration, ownership, precedence, scope, identity, removal, and in-flight lifetime;
- profile registration, composition, inheritance, comparison, import/export, migration, activation, and activation failure atomicity;
- store attachment, load, save, flush, migration persistence, dirty state, and persisted revision;
- atomic file-store behavior when exercised through the service's supported store abstraction;
- backup/recovery integration where the service contract depends on it;
- apply-consumer ordering, dependency validation, publication barriers, and rollback;
- watcher delivery, reentrancy, event ordering, callback failure containment, and diagnostics;
- public lifecycle and configuration-path validation;
- deterministic concurrency and process-crash scenarios that establish service/store invariants.

### 2.2 Out of scope — must remain owned by their dedicated suites

The following are important Configuration guarantees, but this test must not become their sole or duplicate authority:

| Concern | Owning test/source |
|---|---|
| Detailed schema grammar, nested schema semantics, JSON Schema parity, and production metadata rules | `Unit/ConfigurationSchemaContractTests.cpp` |
| Secret protector algorithms, DPAPI/Android bridge behavior, secret-buffer wiping, and ciphertext handling | `Security/ConfigurationSecretStorageTests.cpp` and platform instrumentation |
| Principal/role policy matrix, deny-by-default behavior, tenant isolation, and authorization audit coverage | `Security/ConfigurationAuthorizationAuditTests.cpp` |
| Durable audit append/query/export/retention | `Security/ConfigurationAuditStoreTests.cpp` |
| Authenticator known vectors, HMAC binding, and tamper rejection | `Security/ConfigurationAuthenticatorTests.cpp` |
| Backup repository format, retention, preview, and restore repository semantics | `Security/ConfigurationBackupRepositoryTests.cpp` |
| Platform-private directory and symlink/reparse-point guarantees | `Security/ConfigurationPlatformPathTests.cpp` |
| Cooperative apply cancellation and deadline behavior | `Unit/ConfigurationApplyCancellationTests.cpp` |
| Historical on-disk format compatibility | `Compatibility/ConfigurationFormatMigrationTests.cpp` |
| Installed package usability and Android source parity/application source wiring | script/package-consumer CTest entries and device instrumentation |

The service test may include a narrow integration assertion at these boundaries when required to prove a service invariant. It must not claim the dedicated algorithm, operating-system, packaging, or device guarantee based on that narrow assertion.

### 2.3 No cross-suite substitution

A passing `GPlatformConfigurationTests` must never be reported as proof that all Configuration tests passed. Conversely, a dedicated store or security test cannot substitute for a service-level publication, transaction, or lifecycle assertion.

## 3. Non-negotiable test principles

1. **Observable proof:** every requirement must map to an assertion that fails when the requirement is violated.
2. **Atomic rejection:** a rejected operation must not partially mutate values, schema, context, profile selection, revision, provenance, dirty state, or externally visible events unless the API explicitly documents a separate diagnostic/audit side effect.
3. **Single committed truth:** every public snapshot must represent one coherent revision. Values, active profile, source metadata, and related revision-bound state must never be mixed across commits.
4. **Monotonic revision:** successful state-changing commits advance revision exactly once; failed and semantic no-op operations do not advance it. Overflow is a failure, never wraparound.
5. **Determinism:** identical inputs and initial state produce identical results independent of map insertion order, thread scheduling, filesystem enumeration order, or prior test execution.
6. **Fail closed:** missing stores, invalid schema, stale revisions, authorization failures, corrupt persistence, and unavailable required dependencies must produce explicit errors, not silent fallback to permissive behavior.
7. **No hidden success:** never catch an unexpected exception and continue as if the operation passed. Never turn a failed write into an empty/default configuration.
8. **Isolation:** every test owns its service, stores, files, subscriptions, providers, threads, child processes, and synchronization primitives.
9. **Bounded execution:** concurrency tests use barriers/latches and bounded waits. A timeout is a test failure with diagnostics, not a success condition.
10. **Platform honesty:** compile-time and runtime branches must state which platform behavior they actually exercise. A POSIX process test is not Windows evidence; a source-parity check is not Android device evidence.
11. **No secret leakage:** assertion messages, event captures, logs, diagnostics, and test output must not print plaintext secrets.
12. **No false coverage claims:** source presence, target registration, a successful compile, and an executed test are four different facts and must be reported separately.

## 4. Service state and snapshot invariants

### 4.1 Snapshot consistency

For every successful mutation, capture snapshots before and after the operation and verify:

- the pre-operation snapshot remains unchanged after later commits;
- the new snapshot has one coherent revision;
- all values and `value_sources` entries correspond to that same revision;
- removed keys disappear from both values and provenance;
- the active profile and active-profile key set are published consistently with profile-derived values;
- secret-key metadata is consistent with the values represented by the snapshot;
- no reader can observe an intermediate partially published state.

Snapshots must behave as immutable value objects. A caller retaining an earlier snapshot must not observe subsequent service mutations through aliasing or shared mutable containers.

### 4.2 Revision rules

Test revision behavior for:

- first successful commit;
- multiple independent commits;
- multi-key transaction (one revision, not one per key);
- semantic no-op commit;
- rejected validation;
- stale transaction;
- failed apply preparation or commit;
- failed load/migration;
- failed profile activation;
- revision at the maximum representable value;
- load of a valid persisted revision and save of the captured revision.

A successful state transition advances revision exactly once. A failure must preserve the previous revision. Revision overflow must return a stable error and preserve the full previous state.

### 4.3 Provenance

For every supported source class, assert the effective value and its provenance together. At minimum cover runtime writes, schema defaults, active-profile values, and provider-layer values. When a higher-priority source is removed or becomes inapplicable, the next eligible source must become effective and its provenance must be updated atomically.

Provenance must not retain a source that has been removed, must not claim a profile that is no longer active, and must not expose a secret value.

## 5. Schema definition, defaults, and validation integration

The dedicated schema-contract suite owns exhaustive schema grammar. This file must nevertheless prove that the service enforces schema rules at every service entry point that can publish state.

Required service-level scenarios:

- define a valid rule and read its default;
- reject an invalid or duplicate/conflicting definition without partial schema publication;
- define a default and route it through applicable apply consumers before publishing it;
- reject a default that violates its own type or constraints;
- reject a write with a mismatched type;
- reject invalid numeric values, including non-finite values, regardless of whether explicit numeric bounds exist;
- reject unknown keys when strict mode is enabled;
- distinguish a present null value from an absent key;
- reject invalid data during Load before publication;
- ensure provider values are validated against the current schema at resolution time;
- ensure context changes re-evaluate context-dependent applicability and do not retain a stale value as valid;
- ensure changing the strict-key policy is atomic and does not leave a partially changed schema/state pair.

All rejection tests must compare the entire relevant pre/post state, not just the returned error.

## 6. Values, writes, erasure, and transactions

### 6.1 Typed values and null semantics

Cover the supported value alternatives through the public API. Verify exact type preservation and round-trip behavior. Do not permit implicit coercion unless the API explicitly documents it.

A stored null is a present value. Erasure is a separate operation. Tests must prove the distinction in:

- `Get`;
- `Snapshot().values`;
- `Snapshot().value_sources`;
- change-event operation type;
- transaction Set and Erase;
- schema validation;
- defaults and profile overlays.

A null default must remain distinguishable from the absence of a default.

### 6.2 Transaction lifecycle

A transaction must capture the revision and relevant context/schema assumptions on which it was based. Verify:

- empty transaction behavior;
- one-key and multi-key commit;
- Set followed by Set for the same key;
- Set then Erase and Erase then Set semantics;
- multiple erases;
- invalid transaction rejection as a whole;
- stale transaction rejection after another commit;
- transaction reuse rejection after successful commit;
- failed transaction remains non-committed and cannot leak staged values;
- no partial event publication for rejected transactions;
- concurrent commits preserve every accepted write or return a documented conflict without losing data.

The service must not mark a transaction committed before the corresponding state publication succeeds.

### 6.3 Atomicity oracle

For every failure path, capture and compare at least:

- revision;
- values;
- value sources;
- active profile and profile-derived keys;
- dirty flag;
- persisted revision;
- last apply result where relevant;
- watcher event count and event contents.

Only explicitly documented diagnostics/audit records may change on a rejected operation. A test must state that exception rather than weakening the state comparison.

## 7. Provider layers and resolution

The service must resolve provider values according to explicit layer kind, precedence, scope, override policy, provider identity, and current context.

Required scenarios:

- deterministic precedence when several eligible providers define the same key;
- stable tie behavior or explicit rejection of ambiguous equal-priority providers;
- global and scoped providers;
- application, environment, platform, feature, project, user, and other supported context dimensions;
- immutable/non-overridable values that cannot be shadowed;
- invalid provider identity and duplicate registration;
- provider removal revealing the next eligible source;
- provider destruction/removal while a Resolve call is in flight;
- provider values revalidated against the current schema;
- context revision changes invalidating stale resolution;
- resolution result and provenance referring to the same provider;
- provider exceptions or failures producing a defined failure path without corrupting service state.

A provider must remain alive for the duration of an in-flight call when the service contract promises shared ownership. Tests must use deterministic synchronization to prove this lifetime property.

## 8. Profiles and profile lifecycle

Profiles are typed configuration overlays, not unvalidated text dictionaries.

### 8.1 Registration and persistence

Test valid registration, invalid values, duplicate names, parent references, profile scope/owner, and revision behavior. When a profile store is attached, verify that successful operations persist and can be reopened through a fresh store instance. Invalid profile changes must not change the store revision or active service state.

### 8.2 Composition and inheritance

Cover:

- one parent and multiple parents;
- deterministic parent precedence;
- explicit child override;
- conflicting inherited values without an explicit override;
- missing parent;
- self-reference and indirect inheritance cycles;
- deep but valid inheritance within supported limits;
- schema validation after composition;
- provenance for profile-provided values;
- comparison of two profiles, including added, removed, and changed keys.

Composition must not mutate the stored parent or child profiles.

### 8.3 Activation

Activation is a service-level state transition. It must:

1. resolve the target profile and its inheritance;
2. validate the complete resulting state;
3. calculate the complete change set;
4. run required apply-consumer preparation and commit;
5. publish one coherent snapshot and active-profile identity;
6. dispatch the corresponding events after publication.

If any pre-publication step fails, the prior active profile, values, provenance, revision, and event stream remain intact. Watchers must never observe a half-activated profile.

### 8.4 Import, export, and migration

Test typed import/export round trips and legacy-file conversion only through supported modern adapters. Reject malformed or schema-invalid imports without partial writes. Migration chains must be ordered, contiguous where required, deterministic, and transactional. Successful migrations must persist the upgraded format/version; failed migrations must preserve the previous durable generation and in-memory state.

Preview/commit APIs must bind a preview to its base revision and reject stale or replayed previews. Legacy direct-import compatibility must not be described as equivalent to an authorization-enforced preview/commit workflow.

## 9. Persistence, Save, Flush, and dirty-state semantics

### 9.1 Explicit persistence model

The service contract distinguishes in-memory Commit from durable Save/Flush. Tests must prove:

- a successful Commit changes memory and revision;
- Commit alone does not falsely claim a new durable revision;
- dirty state reflects the relationship between current and persisted revisions;
- Save/Flush persists a captured coherent snapshot;
- a concurrent commit during persistence cannot cause an older captured snapshot to be reported as the newest persisted revision;
- a later Flush persists the newer revision;
- a successful persistence operation clears dirty state only when the persisted revision catches up;
- failed persistence leaves the service dirty and reports the error;
- missing store and detached store behavior is explicit.

### 9.2 Store replacement and generation safety

Where the service test exercises the file store through the public factory, verify:

- replacement of an existing valid file;
- old valid generation remains recoverable until the new generation is safely published;
- independent temporary names for concurrent saves;
- stale and conflicting writer detection;
- primary replacement failure;
- backup publication failure;
- same-revision save repairing a corrupt primary when a valid backup exists;
- corrupt primary recovery from a valid backup;
- oversized input rejection before expensive parsing/allocation;
- format upgrade while preserving readability of supported older generations;
- metadata and provenance survive round trips.

The test must never assume that a successful stream write alone means the data is durable. The persistence implementation's documented flush/sync and atomic-replacement contract must be exercised at the appropriate boundary.

### 9.3 Unique test storage

Every test must use a unique private temporary directory scoped to the process/test invocation. It must not share fixed filenames with parallel test processes. Files must be created with restrictive permissions/ACLs appropriate to the platform, and cleanup must be RAII-managed on both success and failure.

Test paths must not depend on the developer's home directory, current working directory, machine-specific usernames, or repository checkout location.

## 10. Crash recovery and injected failures

Crash and failure-recovery cases must model the documented save stages, not merely simulate a generic failed return.

For each save boundary, verify:

- abrupt process termination leaves either the previous committed generation or the fully committed new generation recoverable;
- no partially written file is accepted as a valid snapshot;
- restart recovery selects the highest valid committed revision;
- a corrupt or unauthenticated candidate is rejected;
- both primary and backup rejection reasons are reported when neither candidate is usable;
- recovery never fabricates defaults and silently treats them as recovered user data;
- injected failures at each stage preserve the last committed generation;
- retry after recovery is safe and idempotent;
- temporary artifacts are either safely cleaned or recognized as uncommitted and ignored.

Use a child-process mode with a narrow, explicit command-line contract. The parent must check the exact child exit code, enforce a bounded wait, and validate recovered data in a fresh process/store instance. Child processes must not mutate unrelated files.

Platform-specific process termination must be guarded and separately reported. A POSIX `fork`/signal test is not a Windows process test. Windows process termination must use the actual test executable and verify its exit status. Do not claim power-loss durability from process-kill tests; true power-loss behavior requires a separate environment-level test.

## 11. Apply consumers and publication barriers

Apply consumers translate configuration changes into subsystem effects. The service must not publish a state that consumers have rejected.

Required contracts:

- consumers register with unique stable identities;
- dependency edges determine a deterministic topological order;
- missing dependencies and dependency cycles are rejected before side effects;
- prepare runs before commit;
- a prepare failure prevents all commits and publication;
- a commit failure triggers rollback for already prepared/committed consumers according to the documented protocol;
- rollback order is deterministic and reverse-safe;
- the prior service snapshot remains visible until the apply operation is accepted;
- restart-required results are surfaced without misreporting the operation as live-applied;
- unregistering a consumer has defined behavior relative to an in-flight apply;
- no callback is invoked while holding a service lock if reentrancy is permitted by the API.

Test doubles must record a precise trace of prepare/commit/rollback calls. Assert the entire trace, not just a final boolean. Test consumers must be deterministic and must not sleep to create race conditions.

Cancellation is primarily owned by `ConfigurationApplyCancellationTests.cpp`. This file may assert only the service-level guarantee that a cancelled/failed apply does not publish a partial snapshot.

## 12. Watchers, events, reentrancy, and diagnostics

### 12.1 Event contract

For each committed change, verify event key, operation, old/new values or redacted representation, revision, ordering, and event count. Multi-key transactions must expose a coherent ordered batch or the documented deterministic per-key sequence.

No-op commits must not emit change events. Rejected commits must not emit success events. Load and profile activation must publish the documented typed events only after their state has been published.

### 12.2 Callback safety

Verify:

- callbacks may read the service reentrantly without deadlock;
- callbacks may perform supported nested operations according to the documented dispatch contract;
- callback exceptions are contained and reported;
- one throwing subscriber does not prevent later subscribers from receiving their events unless the API explicitly specifies otherwise;
- dispatch failures update diagnostics accurately;
- no service mutex is held while invoking arbitrary user callbacks;
- unsubscribe/lifetime behavior is deterministic when subscriptions change during dispatch.

Use barriers and explicit callback entry/release signals for deadlock tests. A timeout must fail the test and include the blocked operation and phase.

### 12.3 Event publisher integration

If an external event publisher is configured, verify success, rejection, and exception behavior. A failed publisher must not cause the service to claim external delivery. The service's in-memory commit and external event-delivery contract must be distinguished explicitly; do not imply distributed exactly-once delivery from an in-process callback.

### 12.4 Diagnostics

Diagnostics must accurately reflect validation failures, persistence failures, callback failures, apply failures, and recovery outcomes. They must be thread-safe snapshots, must not expose secret values, and must not mutate service revision. Test diagnostic counters and last-error metadata with exact expected deltas.

## 13. Security and confidentiality at the service boundary

The dedicated security suites own detailed cryptographic and RBAC validation. The service test must still guard the following integration invariants:

- public Get/Snapshot/Resolve and watcher events do not disclose values marked sensitive;
- sensitive writes and erases use the documented authorization boundary;
- denied operations do not change the secret or revision;
- secret deletion is distinct from writing null;
- error messages and diagnostics do not include secret plaintext;
- failed persistence or recovery does not fall back to writing or returning plaintext;
- a secret's classification/provenance metadata remains coherent through load, save, profile changes, and snapshots;
- production lifecycle requirements are enforced before protected operations are accepted.

Use synthetic secrets that are unmistakably test-only. Search captured event text, diagnostics, and serialized output for the sentinel and assert it is absent wherever redaction is required. Never print the sentinel in a failing assertion message.

Do not test cryptographic correctness here; use the dedicated authenticator and secret-storage tests for that claim.

## 14. Required relationship with other Configuration tests

The service test must remain complementary to the rest of the module:

- `ConfigurationSchemaContractTests.cpp` owns the full schema and exported schema contract.
- `ConfigurationApplyCancellationTests.cpp` owns cancellation-token timing and rollback details.
- `ConfigurationFormatMigrationTests.cpp` owns historical format compatibility.
- Security tests own authorization, audit persistence, authentication, backup repository, secret storage, and platform path hardening.
- Package-consumer and Android checks own package integration and Android source/device boundaries.

When a behavior is tested in both places, the service test must assert the service-level effect while the specialized test asserts the lower-level contract. Avoid two copies of the same long fixture or fragile implementation detail.

Any change to test ownership must update `Tests/TEST_MATRIX.md` and `Tests/CMakeLists.txt` in the same commit. An archived test source is historical material and is not evidence for the modern service.

## 15. Test organization and implementation quality

The source should be organized into named, focused test functions grouped by contract. A reader must be able to locate a failure from its test name without reading a monolithic `main`.

Recommended logical groups:

1. Basic API, path parsing, schema definition, and defaults.
2. Typed values, null/erase semantics, transactions, snapshots, and revisions.
3. Validation, unknown-key policy, context, and provider resolution.
4. Profile registration, composition, persistence, import/export, migration, and activation.
5. Save/Flush, dirty state, file-store generation behavior, and compatibility upgrades.
6. Concurrent commits/saves and process-level recovery.
7. Apply-consumer dependency order, rollback, and publication.
8. Watcher delivery, reentrancy, callback failures, and diagnostics.
9. Secret-redaction and service-boundary security integration.

Each test follows Arrange → Act → Assert:

- Arrange creates only the resources needed for that case.
- Act performs one primary behavior or one deliberately constructed failure.
- Assert verifies both the result and all affected invariants.
- Cleanup is automatic and safe if an assertion or exception interrupts the test.

### 15.1 Assertions

The build must keep assertions active in every configuration that compiles this test. The source-level `NDEBUG` guard and target compile options must agree.

Prefer assertion helpers that include the test name, operation, expected error code, and relevant non-sensitive state. Do not put side-effecting operations solely inside an assertion expression: perform the operation first, then assert on the stored result. This avoids accidental omission or duplicate execution when assertion configuration changes.

Assertions must check exact error categories where the API promises them. Avoid accepting any error as equivalent to the expected failure.

### 15.2 Test doubles

Use small, purpose-built test doubles for stores, providers, apply consumers, publishers, and clocks where the contract requires them. Each double must:

- expose deterministic controls for success/failure;
- record calls in a thread-safe trace when used concurrently;
- avoid hidden global state;
- preserve the same ownership/lifetime semantics as the interface being tested;
- never silently convert failure into success.

A fake store must model the relevant revision and failure semantics; it must not claim filesystem durability.

### 15.3 Concurrency

Do not use arbitrary sleeps as synchronization. Use barriers, latches, condition variables, and bounded waits. Record the participating operation, expected interleaving, and invariant being tested.

Concurrency tests must be repeatable under high scheduler variance. They should assert no lost writes, no duplicate or missing notifications, no torn snapshots, no deadlock, no use-after-free, and no data race observable through the public contract. Where available, run the same targets under ThreadSanitizer or an equivalent race detector in a separate validation job; the ordinary test pass alone is not a race-detector result.

### 15.4 Cleanup and resource ownership

Use RAII for:

- temporary directories and files;
- watcher subscriptions;
- registered providers and apply consumers;
- child processes and handles;
- threads and synchronization objects;
- injected failure hooks.

A test must not leave a worker thread joinable, a process running, a stale lock file, or a test artifact that can affect a later run.

## 16. Test inventory and traceability

Every required behavior must map to one or more named test functions and be registered through the intended CMake target. Keep a traceability table in this document or a nearby maintained matrix with these columns:

| Contract | Test function | Observable assertion | Platform | Owner |
|---|---|---|---|---|
| Snapshot/revision atomicity | named test | full before/after state and revision | all supported | service |
| Stale transaction | named test | conflict + unchanged state | all supported | service |
| Profile activation | named test | one coherent snapshot/event sequence | all supported | service |
| Concurrent persistence | named test | no torn generation/lost update | supported host | store/service |
| Crash recovery | named test | last committed generation recovered | platform-specific | store |
| Apply rollback | named test | exact consumer call trace + unchanged snapshot | all supported | service/apply |
| Watcher reentrancy | named test | bounded completion + correct state | all supported | service |
| Secret redaction | named test | sentinel absent from public surfaces | all supported | service/security |

Names in this table are identifiers, not evidence by themselves. The implementation must contain the assertions, the test must be called by `main`, and the CMake target must be registered.

The current source inventory should be reviewed against these behavior groups whenever the implementation changes. Do not infer completeness from the number of test functions or assertions.

## 17. CMake and execution contract

The source is expected to be built as `GPlatformConfigurationTests`, linked against `GPlatform::Configuration`, and registered as `GPlatformConfigurationTests` in CTest.

The target must:

- compile as C++20 through the owning module;
- link only the module's public target and required platform libraries;
- retain active assertions in Debug and Release-like configurations;
- be included only when the module or repository test option enables tests;
- avoid depending on undeclared internal include paths;
- preserve platform guards around OS-specific process and filesystem APIs.

A successful configure/build proves compilation only. A successful CTest invocation proves only the tests actually selected and executed in that environment. Record generator, compiler, build configuration, platform, command, exit status, and test count when reporting execution.

Do not run a test by manually compiling a partial source with different flags and then report it as the registered CTest target.

## 18. Platform matrix

Configuration Phase 1 explicitly supports Windows and Android. The service test must not imply Linux or macOS support merely because a source file contains POSIX branches.

| Environment | Required evidence |
|---|---|
| Windows | compile and run the registered service target; exercise Windows-specific process termination and filesystem branches where available |
| Android host/toolchain | compile the module and service target for the selected ABI; report cross-compile separately from device execution |
| Android device/emulator | use the dedicated instrumentation suite for Keystore/JNI claims; this service test is not a device instrumentation substitute |
| Linux/macOS | unsupported by the module's current CMake contract; do not claim support or successful platform coverage |

Platform-specific cases must be visible in test names or test diagnostics. Conditional compilation must not silently remove the only evidence for a required behavior without an explicit platform-matrix note.

## 19. Failure reporting and evidence standard

A test failure report must include:

- exact test executable/CTest name;
- failing test function and assertion/contract;
- platform, compiler, configuration, and relevant feature flags;
- expected and actual error code or state invariant;
- whether failure occurred during arrange, act, cleanup, or recovery;
- non-sensitive diagnostic context;
- whether the failure is deterministic or reproduced under repetition.

A test success report must include the exact command and environment. Do not state “all tests pass” when only this target was run. Do not state “crash safe”, “power-loss safe”, “race free”, “secure”, or “Android verified” based on a narrower test than the claim requires.

## 20. Definition of done

This test source is ready for production-grade acceptance only when all of the following are true:

- [ ] Every in-scope service invariant in this specification has an executable test or a documented, justified owner elsewhere.
- [ ] Every test function is called by the test entry point or registered as an independently executed test.
- [ ] The source is linked to the current public Configuration target, not legacy APIs.
- [ ] Assertions remain active in all supported build configurations.
- [ ] Failures compare complete relevant state and prove atomicity.
- [ ] Test data and filesystem artifacts are isolated and cleaned by RAII.
- [ ] Concurrency tests use deterministic synchronization and bounded waits.
- [ ] Crash tests validate recovery using a fresh process/store and distinguish process termination from power loss.
- [ ] Platform-specific branches are built and executed on their actual platforms before platform claims are made.
- [ ] The test matrix and CMake registrations match the actual active test inventory.
- [ ] Dedicated security, schema, compatibility, package, and Android suites remain independently responsible for their guarantees.
- [ ] Build and test results are reported only after they have actually been run.

A checklist item is not complete because it appears in this document. Completion requires implementation, registration, execution, and recorded evidence at the level stated above.

## 21. Change-control rules

When the public service contract changes:

1. identify the affected invariant and the owning test group;
2. add or update a focused test before relying on the new behavior;
3. preserve regression coverage for the previous contract unless an intentional breaking change is documented;
4. update `Tests/TEST_MATRIX.md` if ownership or active sources change;
5. update `Tests/CMakeLists.txt` when sources or targets change;
6. update this specification when the intended contract changes;
7. report compilation, execution, platform, and coverage evidence separately.

Do not weaken an assertion merely to accommodate an implementation defect. Correct the implementation or explicitly revise the contract with a documented compatibility decision.

---

**Final rule:** this file is a specification of what the service test must prove. It must remain stricter than a description of whatever happens to pass today, and it must never be used to convert an unimplemented requirement into a claimed capability.
