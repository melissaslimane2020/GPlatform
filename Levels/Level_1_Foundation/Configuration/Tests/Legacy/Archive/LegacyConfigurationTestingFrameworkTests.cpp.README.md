# LegacyConfigurationTestingFrameworkTests — Historical Test Contract and Archive Specification

> **Status:** Archived historical regression source  
> **Owning system:** `Levels/Level_1_Foundation/Configuration`  
> **Source:** `Tests/Legacy/Archive/LegacyConfigurationTestingFrameworkTests.cpp`  
> **Document role:** Normative description of the quality, intent, boundaries, and replacement coverage that this archived test is expected to represent.  
> **Important:** This document describes the required engineering standard and the intended evidence model. It does not claim that the archived source currently satisfies that standard, that it is part of the active build, or that any test described here has been executed.

---

## 1. Purpose and architectural position

`LegacyConfigurationTestingFrameworkTests.cpp` is a historical integration-style test program retained to preserve evidence about an earlier Configuration API generation. Its value is the set of regression concerns it records: format migration, preservation of unknown extension values, corruption recovery, concurrent persistence, profile loading, layered configuration, event publication, revision changes, and save/reload continuity.

It is not the current Configuration testing framework, a supported compatibility layer, or an implementation of the current public Configuration contract. It must remain under:

```text
Levels/Level_1_Foundation/Configuration/Tests/Legacy/Archive/
```

The authoritative current API is the module-owned `GPlatform::Configuration` target and its public headers under `Configuration/include/GPlatform/Configuration/`. The archived source includes historical `GPlatform/Core/...` headers and uses the former `GPlatform::Core` facade. That historical dependency is a boundary to document, not a reason to recreate obsolete headers, restore an old target, or keep two competing configuration implementations alive.

The archive is evidence of former behavior and test intent. New behavior belongs in active tests that exercise the current public API and are registered against `GPlatform::Configuration`.

## 2. What the historical source exercises

The source currently groups its scenarios into four functions, invoked from one `main()`:

| Historical scenario | Intent represented by the scenario | Evidence boundary |
|---|---|---|
| Compatibility and migration | Migrate a version-1 file to version 2; preserve the original; report migration steps; rename known keys; retain unknown extension keys; reject a future version instead of silently downgrading it. | Does not establish a complete, versioned migration framework, atomic migration under interruption, or current-format compatibility. |
| Corruption and recovery | Save successive generations; retain a backup; reject a checksum-invalid primary; recover a verified backup; leave the destination object unchanged when both generations are invalid. | Does not establish power-loss durability, authenticated integrity, multi-generation retention, or all crash windows. |
| Concurrent persistence | Run multiple writers and readers against one path; require successful complete snapshots and a parseable final generation. | Does not prove cross-process serialization, deterministic writer ordering, race freedom, starvation freedom, or correctness under process termination. |
| System integration | Load an Editor profile, apply a project layer, commit effective values, publish configuration change events, advance a revision, save, and reload. | Does not prove the current Profile/Layer/Apply contracts, authorization, durable audit, or integration with every production consumer. |

The historical source also uses a fixed temporary directory name, deletes that directory before and after execution, uses a single executable entry point, and depends on old API types. Those choices must not be mistaken for a suitable pattern for new tests.

## 3. Normative principles for any successor tests

A successor test suite must satisfy all of the following:

1. **Test the current contract.** Compile against the public `GPlatform::Configuration` API. Do not add compatibility facades or private implementation access solely to revive this archived test.
2. **Test observable behavior.** Assert externally visible results, error categories, unchanged state after failure, revision semantics, persisted bytes where appropriate, and emitted events. Do not assert private implementation details unless a narrowly scoped white-box test is explicitly justified.
3. **Use production paths.** Exercise the real service, resolver, validator, serializer, store, migration, backup, authorization, audit, and platform protector components through their supported composition. A mock may isolate a genuine boundary, but it must not replace the behavior under test.
4. **Be deterministic.** No dependence on test order, wall-clock timing without a controlled clock, global mutable state, shared fixed paths, machine-specific directories, or network access.
5. **Isolate all resources.** Each test owns a unique temporary root and unique files. Cleanup must be RAII-based and safe after partial setup. Never remove a broad or predictable directory that may contain user data.
6. **Make failures diagnosable.** Every assertion identifies the contract and scenario. Errors include safe context such as operation, key path, revision, and error code; they must never include secret values.
7. **Preserve state on rejected operations.** Invalid input, failed migration, failed recovery, denied authorization, and failed Apply must not partially mutate committed state.
8. **Exercise failure paths.** Success-only round trips are insufficient for persistence, migration, recovery, security, or concurrency contracts.
9. **Keep platform claims honest.** A simulated protector is not evidence of DPAPI or Android Keystore behavior. Native platform tests must run on the corresponding platform and report their environment.
10. **Keep the archive inert.** Do not add this source to active CMake targets or CTest. The archive is not a second test suite.

## 4. Required test architecture

The current and future Configuration tests should be organized by the contract under test, rather than rebuilding a monolithic legacy executable:

- **Unit:** value semantics, paths, schema rules, validation, resolver precedence, transactions, revision behavior, deterministic serialization, error mapping, and state invariants.
- **Integration:** service-to-store, service-to-resolver, schema-to-validation, profile import/application, Apply lifecycle, event publication, audit integration, and installed-package consumption.
- **Compatibility:** supported historical file versions, explicit migration chains, unknown-field policy, future-version rejection, round-trip compatibility, and migration idempotence where promised.
- **Persistence / Recovery:** atomic replacement, snapshot metadata, backup generations, authenticated integrity, interruption recovery, cleanup, and failure injection.
- **Concurrency:** simultaneous readers/writers, transaction conflicts, observer reentrancy, shutdown, cancellation, and cross-process coordination when that contract is supported.
- **Security:** principal-based authorization, secret protection and reveal boundaries, audit ordering, redaction, tamper detection, path handling, and platform-specific guarantees.
- **Stress / Soak:** large snapshots, many settings, repeated migration/save/load cycles, high contention, bounded resource use, and long-running stability.
- **Package / Platform:** installed consumer tests and native Windows/Android integration tests.

Each test must have one clear owner and be registered once. Avoid duplicate coverage that silently tests different implementations under the same name.

## 5. Migration and format-compatibility contract

A production-grade migration path must be explicit and monotonic:

- Every persisted document identifies its format/schema version unambiguously.
- Each migration step declares its source and destination versions, preconditions, transformation, and failure behavior.
- The migration manager applies a valid chain in order; it must not skip an unknown required step or downgrade a newer document.
- The original source remains recoverable until the migrated document is durably committed and validated.
- A failed migration leaves the original bytes and active in-memory configuration unchanged.
- Unknown keys follow a documented extension policy. If forward-compatible preservation is promised, extension values must survive migration and serialization without lossy reinterpretation.
- Renames, type conversions, removed keys, defaults, and conflict resolution are explicit and reported.
- Migration reports identify source/target versions and applied steps without disclosing secret values.
- Repeating a completed migration must have a defined result; it must not repeatedly transform values or create unbounded backups.
- Malformed, truncated, oversized, duplicate, invalidly encoded, and future-version documents are rejected safely.
- Migration tests include valid chains, missing steps, invalid source version, future version, invalid transformed value, unknown extension data, interrupted commit, backup failure, and retry after interruption.

A migration success assertion must verify the resulting semantic snapshot, persisted version, preservation policy, and recoverability of the original—not merely that the migration function returned true.

## 6. Persistence, atomicity, and recovery contract

The persistence layer must expose a clear durability contract and implement it consistently on each supported platform.

### 6.1 Atomic save

- Serialize a stable immutable snapshot with an explicit format version and revision.
- Validate the serialized representation before publication.
- Write to a unique temporary file in the destination filesystem; do not share a fixed temporary filename between writers.
- Detect short writes, flush failures, close failures, permission errors, disk-full conditions, and replacement failures.
- Flush file data and, where the platform contract requires it, the containing directory/metadata before reporting durable success.
- Publish through the platform's atomic replacement primitive where available.
- Preserve the last known-good generation until the new generation has been fully verified and committed.
- Clean up abandoned temporary files without deleting another writer's active temporary file.
- Define cross-process locking or conflict detection if multiple processes may write the same configuration path.

### 6.2 Recovery

- Verify version, structure, bounds, checksum/authentication, and metadata before accepting a candidate generation.
- Define the precedence of primary, backup, and any journal/manifest records.
- Never restore a backup that fails integrity verification.
- Do not mutate the caller's destination snapshot until a complete candidate has been parsed, verified, and validated.
- Report which generation was loaded and whether restoration occurred.
- Preserve enough evidence to diagnose recovery without logging configuration values or secrets.
- Define behavior when all generations are invalid, when cleanup fails, and when recovery itself is interrupted.

### 6.3 Required failure-injection matrix

At minimum, inject failures at: temporary-file creation, partial write, flush, close, integrity generation, backup creation, atomic replacement, directory flush, backup verification, primary read, backup read, recovery replacement, and cleanup. For every injected failure, assert the returned error, unchanged in-memory state where required, preserved last-known-good data, and absence of false success.

A test that merely corrupts a file after a successful save is useful but does not replace crash-window or write-stage failure injection.

## 7. Concurrency and transaction contract

Concurrency tests must target the actual guarantees declared by the public API.

- State whether service reads are snapshot-consistent and whether writes are serialized, optimistic, or conflict-detected.
- Revisions are monotonic within their documented scope. A failed or no-op operation must follow the specified revision rule.
- Transactions either commit all validated changes or none; conflicting base revisions must be detected according to the contract.
- Readers must never observe a partially serialized or partially committed configuration.
- Multiple writers must not silently overwrite a newer revision unless last-writer-wins is explicitly documented.
- Cancellation and shutdown must have defined linearization and completion semantics.
- Observer callbacks must not execute while internal state locks are held unless a documented and proven safe contract requires it. Reentrant observers must not deadlock the service.
- Callback exceptions must be isolated and surfaced through a defined diagnostic/error policy; they must not roll back an already committed state or prevent unrelated observers from receiving a notification unless the contract says otherwise.
- Cross-process behavior must be tested separately from in-process thread contention.

Tests should use barriers, latches, controlled schedulers, deterministic hooks, and bounded timeouts. Avoid arbitrary sleeps as the primary synchronization mechanism. Every worker must be joined, and test failure must not leave detached threads or resources behind.

## 8. Profiles, layers, resolution, and Apply

A successor to the historical integration scenario must verify the current contracts for each distinct operation:

- Profile identity, scope, ownership, schema compatibility, inheritance, import/export policy, and invalid-profile rejection.
- Layer identity, precedence, source attribution, deterministic merge, removal, and conflict reporting.
- Resolver output includes the effective value and sufficient provenance to explain which source won and why.
- Invalid higher-priority values must follow an explicit policy; they must not silently corrupt a valid lower-priority effective value.
- Applying a profile or layer must validate the complete candidate before publication.
- Preview must not mutate live state.
- Commit must be atomic with a defined base revision/conflict rule.
- Apply operations must report applied, rejected, deferred, restart-required, cancelled, and failed outcomes distinctly where applicable.
- Partial application must have a documented compensation/rollback strategy; an error must not be reported as full success.
- Consumers must receive only the settings they own or are authorized to observe.

Tests must cover precedence collisions, missing dependencies, invalid profile versions, unknown extensions, import preview/commit separation, stale preview tokens, base-revision changes, cancellation, consumer rejection, rollback, and repeat application.

## 9. Events, observers, and revision consistency

Configuration notifications are part of the observable service contract:

- Events are emitted only after a successful committed state transition.
- Each event carries the committed revision and a safe change description.
- Batch changes produce a coherent batch notification; per-key notifications must correspond to the same committed revision.
- No-op updates and rejected operations must not emit change events unless a separately documented diagnostic event is intended.
- Event payloads must not contain secret values, raw serialized snapshots, or sensitive previous/new values.
- Observer failure must not corrupt committed configuration state.
- Reentrancy, subscription removal, observer lifetime, and shutdown races must be defined and tested.
- Event ordering and delivery guarantees must be stated; tests must not assume stronger ordering than the EventBus contract provides.

A test must distinguish state commit from notification delivery. It must not infer successful persistence or successful downstream Apply merely because an event was observed.

## 10. Security and secret-handling contract

The current Configuration security model is principal- and policy-based. Successor tests must not rely on the legacy assumption that a key name alone establishes sensitivity.

Required properties include:

- Explicit schema metadata classifies secret/sensitive values.
- Authorization is deny-by-default and checks the operation, principal, scope, path, and relevant context.
- Read, write, erase, Apply, import/export, audit access, and secret reveal are distinct capabilities where the contract requires them.
- Missing identity, empty correlation context, invalid scope, and unavailable policy are rejected in protected/production operation.
- Secret values are protected before persistence and revealed only through the explicit authorized API.
- Ordinary snapshots, events, diagnostics, profile exports, backup listings, and error messages expose redacted values or metadata only.
- Integrity verification detects tampering before a snapshot is accepted.
- Audit records contain actor/context/action/result/reason/correlation/revision metadata, not secret values.
- If audit-before-read is required, failure to durably record the authorization decision prevents the secret from being revealed.
- A simulated provider and native DPAPI/Android Keystore provider are reported as different evidence classes.
- File/path tests cover traversal, symlinks/reparse points, replacement races, permissions, and platform-specific TOCTOU guarantees where applicable.
- Test fixtures use synthetic secrets only. Assertions must verify that known sentinel secrets do not appear in files, backups, exports, logs, event payloads, diagnostics, or failure text.

Never place real credentials, tokens, keys, or user data in tests or committed fixtures.

## 11. Test fixture and cleanup requirements

A safe test harness must provide:

- A unique per-test temporary directory, preferably created by a fixture/RAII helper.
- A unique namespace for each concurrent worker and each generated file.
- Explicit binary/text write helpers that check open, write, flush, and close outcomes.
- Deterministic cleanup on success and exception; cleanup errors must be observable without masking the primary test failure.
- No unconditional `remove_all` against a shared fixed path.
- No reliance on the current working directory unless the test is specifically validating path resolution.
- A controlled clock and deterministic ID/randomness source when the behavior depends on time or generated identifiers.
- Bounded loops and timeouts, with clear diagnostics on timeout.
- A way to retain a failing fixture only when explicitly requested by a test/debug option; default runs must clean up their own data.

The harness itself must be tested: fixture creation failure, cleanup failure, concurrent fixture creation, path collision resistance, and exception unwinding.

## 12. Test quality, assertions, and reporting

Every test case should state:
- the contract and risk being tested;
- preconditions and fixture data;
- the operation under test;
- expected state transition or rejection;
- observable postconditions;
- cleanup and resource ownership.

Assertions must remain active in both Debug and Release. Prefer the repository's established test/assertion conventions and ensure release configuration does not compile away required checks.

Test output should identify the test suite, scenario, platform, build configuration, and result. It must not print secrets. Failures should report stable error codes and safe identifiers rather than relying only on free-form messages.

A green test process is evidence only for the scenarios it actually ran. It does not prove untested platform implementations, process-crash behavior, power-loss durability, race freedom, or complete system integration.

## 13. Build registration and ownership

The archived source must remain excluded from active CMake and CTest registration. The active Configuration test build should:

- link tests to `GPlatform::Configuration`;
- register each active executable or script test once;
- keep platform-only tests behind the appropriate platform condition;
- preserve assertions in Release where required;
- include installed-package consumer verification;
- avoid linking the removed `GPlatform::Core` facade as a shortcut;
- keep test names and ownership aligned with the actual behavior tested.

New replacement tests should be placed in the appropriate active directory (`Unit`, `Integration`, `Compatibility`, `Security`, `Concurrency`, `FailureRecovery`, or another explicitly owned category) and registered in the Configuration test CMake file. If a new category is introduced, its purpose and registration must be explicit.

## 14. Mapping from the archived scenarios to current test ownership

The historical test's concerns are not abandoned, but they must be re-expressed through the current API and split by ownership.

| Archived concern | Current replacement ownership (indicative; confirm current source and CMake before extending) |
|---|---|
| Legacy format migration and unknown-field preservation | `Tests/Compatibility/ConfigurationFormatMigrationTests.cpp` |
| Atomic save, backup validation, and recovery | `Tests/Security/ConfigurationBackupRepositoryTests.cpp` plus persistence/recovery-focused tests |
| Service state, revision, transactions, and profile/layer behavior | `Tests/Unit/ConfigurationServiceTests.cpp`, `Tests/Unit/ConfigurationSchemaContractTests.cpp`, and dedicated integration tests |
| Secret handling and platform paths | `Tests/Security/ConfigurationSecretStorageTests.cpp`, `ConfigurationPlatformPathTests.cpp`, and native platform integration tests |
| Audit, authorization, and content integrity | `Tests/Security/ConfigurationAuthorizationAuditTests.cpp`, `ConfigurationAuditStoreTests.cpp`, and `ConfigurationAuthenticatorTests.cpp` |
| Event delivery and consumer integration | Dedicated active integration tests owned by the Configuration service and the relevant event contract |

This table is a responsibility map, not a claim that every historical assertion has already been replaced or that every listed test has passed. Review current test sources and CMake registration before claiming coverage.

## 15. Acceptance criteria for a complete successor

A successor suite is acceptable only when all applicable criteria are evidenced:

- [ ] It builds against the current public Configuration API without legacy compatibility shims.
- [ ] It is registered in the active Configuration CMake/CTest graph exactly once.
- [ ] Migration tests cover supported versions, unknown fields, future versions, invalid transformations, and interruption safety.
- [ ] Persistence tests cover atomic publication, concurrent writers, integrity checks, and failure injection.
- [ ] Recovery tests prove that invalid candidates are rejected and the destination remains unchanged on failure.
- [ ] Concurrency tests use deterministic coordination and cover readers, writers, conflicts, reentrancy, cancellation, and shutdown as promised.
- [ ] Profile/layer/resolver tests prove precedence, provenance, preview/commit separation, and rollback behavior.
- [ ] Event tests prove revision coherence, no notification on rejected/no-op operations, safe payloads, and observer-failure isolation.
- [ ] Security tests prove deny-by-default authorization, secret redaction, audit ordering, tamper rejection, and platform-specific behavior.
- [ ] Fixtures are unique, isolated, bounded, and safely cleaned after failures.
- [ ] Debug and Release assertions remain effective.
- [ ] Native platform tests are distinguished from simulations and run only on their supported platform.
- [ ] Test reports record exact commands, environment, target, and observed exit status.
- [ ] No documentation claims an unexecuted test passed.
- [ ] The archive remains excluded from active build registration.

## 16. Explicit non-goals

This archived source and its README must not be used to:

- restore the former `GPlatform::Core` configuration facade;
- create duplicate service, resolver, profile, layer, persistence, migration, or security implementations;
- claim the current Configuration system is complete;
- claim full crash/power-loss safety from a post-write corruption test;
- claim cross-process correctness from threads in one process;
- claim native DPAPI or Android Keystore security from a fake provider;
- treat a profile-load success as proof of all profile lifecycle contracts;
- treat an event notification as proof of durable save or successful Apply;
- re-enable the archived test executable in the active CMake graph.

## 17. Repository evidence and verification status

The repository baseline inspected for this document was remote `main` at:

```text
eecfb9652dba3657061bff37ef2c70ecb9f94480
```

The fresh recursive Git tree contained 2,909 entries and was not marked truncated. The Configuration subtree contained 235 entries (196 blobs); the legacy archive contained 11 entries. The target source and the archive policy, Configuration product README, technical contracts, active test CMake registration, module CMake configuration, repository agent instructions, ownership/build references, and all four workflow definitions were inspected for this documentation change. This was a fresh tree inventory and focused source review; it is not a claim that every blob in the 2,909-entry repository was opened and read line by line.

Observed repository facts relevant to this file:

- The archived source is present under `Tests/Legacy/Archive`.
- The legacy archive policy says archived sources are retained as historical regression evidence and are not active tests.
- The active Configuration test CMake file registers current `GPlatform::Configuration` tests and does not register this archived source.
- The module uses C++20 and selects Windows or Android platform implementations; unsupported platform backends are explicitly deferred by the module build configuration.
- The historical source uses the old `GPlatform::Core` API and one `main()` entry point.

**Verification status for this documentation change:**

- Source inspection: performed for the target source and the referenced policy/build contracts.
- Documentation consistency review: required before commit and after remote write.
- C++ build: not run; this change does not modify C++ sources.
- CTest: not run.
- Windows/MSVC and Android native tests: not run.
- Runtime, concurrency, crash-recovery, and security guarantees: not newly verified by this documentation-only change.

The existence of a test source or a design statement in this README is not proof that the behavior is implemented, integrated, or tested successfully. Use the current implementation, active test registration, and actual execution reports as the evidence source.

## 18. Maintenance rules

Update this document when the archived source changes, its archive status changes, the current public API boundary changes, or its replacement-test ownership changes. Any proposed reactivation requires an explicit architecture decision and a real migration to the current API; merely making the old source compile is not sufficient.

Keep this document aligned with:
- `Configuration/README.md` — final product vision and requirements;
- `Configuration/Documentation/TECHNICAL_CONTRACTS.md` — implementation contracts and evidence status;
- `Configuration/Tests/Legacy/README.md` — archive policy and replacement ownership;
- `Configuration/Tests/CMakeLists.txt` — actual active test registration;
- `Configuration/CMakeLists.txt` — module target, platform selection, and package contract;
- `Levels/TEST_OWNERSHIP.md` and `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md` — repository-wide test and domain ownership.

When this document and executable behavior disagree, do not silently reinterpret the test. Record the discrepancy, correct the implementation or the documentation through the owning system, and keep evidence labels precise.
