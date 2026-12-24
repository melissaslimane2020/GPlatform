# LegacyConfigurationValidationTests.cpp — Archive Specification and Migration Guide

> **Status: Archived historical source.** This document describes the engineering contract that a correct, modern configuration-validation test suite must establish. It does not claim that the archived executable is built, registered with CTest, currently passes, or proves the behavior of the modern Configuration service.

## 1. Purpose and authority

`LegacyConfigurationValidationTests.cpp` is retained as historical evidence of an earlier validation API. Its role is to help maintainers understand the validation behaviors that were once exercised and to map those behaviors to the current `GPlatform::Configuration` contracts.

The authoritative sources for current behavior and test classification are:

- `../README.md` — intended Configuration product capabilities and acceptance criteria.
- `../../README.md` — module-level product vision and scope.
- `../../Documentation/TECHNICAL_CONTRACTS.md` — implementation boundaries, known limitations, and evidence-qualified status.
- `../../Documentation/DECISIONS.md` — compatibility, profile, scope, and persistence decisions.
- `../../TEST_MATRIX.md` — authoritative classification of active, compatibility, and archived test sources.
- `../../Tests/CMakeLists.txt` — actual test executable and CTest registration declarations.

If this document and those sources disagree, the current public API, technical contracts, decisions, test matrix, and CMake registration take precedence. Git history remains the authority for historical change chronology.

## 2. What the archived source historically exercises

The source includes the old `GPlatform/Core/Configuration.hpp` and `GPlatform/Core/EventBus.hpp` APIs. Its single executable uses exception-based assertions and a hand-built schema. The visible scenarios cover:

1. Enumeration definitions and allowed values.
2. Numeric bounds and integer-vs-fractional validation.
3. Required settings and default initialization.
4. Cross-setting dependency rules, including required and forbidden dependent values.
5. Rejection of invalid single-setting changes without mutating live state.
6. Atomic multi-setting updates for related values.
7. Rejection of NaN and out-of-range numeric values.
8. Structured validation diagnostics containing a key, value, code, and message.
9. Transactional file loading: invalid input must not partially replace the live configuration.
10. Valid load/save behavior and typed integer retrieval.
11. Rejection of impossible schema defaults and references to unknown dependency keys.
12. Change notifications for committed changes, including batch and per-key events, revision consistency, no-op suppression, and observer exception isolation.

These are historical scenarios, not proof of present-day service behavior. The test's old types, semantics, and event contracts must not be assumed to be source-compatible with the modern API.

## 3. Modern ownership and API boundary

The current module is based on `GPlatform::Configuration`, not the archived `GPlatform::Core::Configuration` API. Modern validation is a collaboration between:

- `ConfigurationSchema` and `ConfigurationRule`: typed setting contracts, defaults, constraints, metadata, scope, platform/environment applicability, mutability, apply policy, and schema versions.
- `ConfigurationValidator`: validation of values and complete candidate snapshots against the schema and context.
- `ConfigurationService`: the service boundary for definitions, transactions, reads/writes, loading, applying, profiles, authorization, and lifecycle.
- `ConfigurationTransaction`: a candidate change set that must be validated and committed atomically.
- `ConfigurationSnapshot`: a coherent revision of values and related state.
- `ConfigurationStore`: persistence boundary; storage must not bypass schema validation.
- `ConfigurationEvents` and the service's event-publishing boundary: notifications must describe committed state, not speculative or rejected changes.

The current schema also includes nested rules, unknown-key policy, contract/minimum-reader versions, migrations, production metadata validation, and contextual applicability. Tests must exercise the public contracts rather than reaching into implementation details or reconstructing internal state.

## 4. Required behavior of a production-grade validation test suite

A modern suite that replaces the historical evidence should prove the following independently observable contracts.

### 4.1 Schema definition and registration

- Accept valid, well-formed paths and supported value types.
- Reject duplicate or malformed definitions, unsupported types, impossible bounds, invalid defaults, malformed constraints, and invalid migration/version declarations.
- Validate defaults against the complete rule, including type, range, allowed values, length, pattern, nested shape, and applicability.
- Reject constraints whose source or target paths do not exist or whose operands are invalid.
- Define deterministic behavior for schema revisions and changes to schema policy.
- Enforce production metadata requirements at the explicit production-contract boundary; draft schemas may remain incomplete until that boundary is requested.

### 4.2 Primitive and structured values

- Validate booleans, signed integers, finite numbers, strings, and every supported structured value without lossy coercion.
- Reject NaN, positive/negative infinity, overflow, fractional values where integers are required, malformed encodings, and values outside inclusive/exclusive limits as specified by the contract.
- Test string length using the documented character model, including UTF-8 multibyte input.
- Test full-string pattern semantics and each supported format validator; heuristic validation must not be described as standards-compliant validation.
- Validate nested objects and arrays recursively, including required properties, unknown-property policy, item rules, uniqueness, cardinality, and maximum nesting depth.
- Ensure diagnostics identify the relevant path and stable machine-readable error category without leaking secret contents.

### 4.3 Whole-snapshot invariants and dependencies

- Exercise every constraint kind: Requires, Forbids, Equals, and NotEquals.
- Cover missing trigger/target values, matching and non-matching triggers, allowed and forbidden target values, and combinations of multiple constraints.
- Verify that a candidate snapshot is judged as a whole; related values must be changeable together when their final combined state is valid.
- Verify that invalid candidates never mutate live values, source provenance, active profile, dirty state, or revision.
- Verify deterministic results regardless of insertion order where the contract promises order independence.

### 4.4 Context and applicability

- Exercise application, environment, platform, feature, and scope restrictions.
- Verify behavior both when a rule applies and when it is outside the current context.
- Verify required values only in the scopes and contexts where the rule applies.
- Test context changes against the documented lifecycle and revision rules; do not silently reuse validation results computed for a different context.

### 4.5 Transactions and atomicity

- A rejected Set or transaction must leave the full observable state unchanged.
- A valid multi-key transaction must publish one coherent committed revision.
- Conflicting concurrent commits must not overwrite newer state silently.
- No-op updates must follow the documented idempotency and notification policy.
- Failed persistence or apply operations must have explicit, tested state semantics; memory commit, persistence flush, and consumer apply are distinct lifecycle stages.
- If apply consumers participate, test prepare/apply/rollback ordering, cancellation cooperation, failure propagation, and the limits of timeout guarantees.

### 4.6 Load, save, and recovery

- Parse into a candidate snapshot, migrate it, validate it, and only then publish it.
- Invalid syntax, unknown keys under a closed schema, invalid values, failed migrations, unsupported reader versions, and dependency violations must not partially apply.
- Verify format-version persistence, migration ordering, idempotency, and rejection of unsupported downgrade/upgrade paths.
- Exercise interrupted writes, temporary-file collisions, concurrent saves, process interruption, backup recovery, and cleanup failures where the relevant store promises those guarantees.
- Distinguish in-memory commit from durable persistence and verify revision tracking.
- Use unique per-test temporary directories and deterministic cleanup; avoid shared fixed filenames that can collide across parallel processes.

### 4.7 Events and observers

- Emit notifications only for committed changes.
- Verify one coherent batch notification per committed batch and the documented per-key notification behavior.
- Ensure all events from one commit carry the same committed revision and describe the same resulting state.
- Suppress notifications for rejected updates and according to the documented no-op policy.
- Test observer exceptions, re-entrant observers, subscription lifetime, concurrent publication, and shutdown behavior.
- Never invoke external observer code while holding service state locks if the contract requires lock isolation.
- A notification failure must not retroactively misrepresent whether the state commit occurred; its semantics must be explicit and tested.

### 4.8 Security and privacy boundaries

- Test authorization independently from value validation: a valid value must still be rejected when the principal lacks permission.
- Verify deny-by-default behavior, resource scope, organization/tenant isolation, and trusted principal construction at the host boundary.
- Verify secret redaction in snapshots, events, diagnostics, errors, and audit records.
- Verify audit records contain action metadata but never plaintext secret values.
- Verify that a failed required pre-commit audit write blocks the protected operation.
- Exercise authenticated persistence and tamper detection where configured; a plain checksum must not be represented as keyed authenticity.
- Keep platform path, symlink/reparse-point, secret-protector, and platform-keystore tests in their dedicated security/integration suites rather than hiding them inside a generic validation test.

## 5. Test architecture and organization

Validation should not be represented by one oversized legacy executable. Organize modern tests by contract and risk, with each source registered in the module's CMake and classified in `TEST_MATRIX.md`.

Recommended responsibilities:

| Test area | Responsibility |
|---|---|
| Unit / Schema contract | Rule registration, defaults, constraints, versions, nested schema, JSON Schema export |
| Unit / Validator | Primitive, structured, contextual, and whole-snapshot validation |
| Unit / Transaction | Atomic commit, rollback, revisions, no-op semantics |
| Unit / Service lifecycle | Load, save, flush, apply, profiles, migration lifecycle |
| Integration / Persistence | Real store round trips, invalid-file rejection, recovery and backup workflows |
| Concurrency | Simultaneous transactions, reads, writes, observers, and saves |
| Failure recovery | Fault injection at parse, migration, validation, write, flush, backup, apply, rollback, and cleanup boundaries |
| Security | Authorization, redaction, audit, integrity/authentication, path safety, and secret handling |
| Compatibility | Historical format fixtures consumed by the modern implementation |
| Package consumer | Installed public package consumed by a clean external target |

Each test should have a single clear behavioral purpose, deterministic setup, explicit assertions, bounded execution, isolated temporary resources, and cleanup that runs on both success and failure. Avoid tests whose only assertion is that a call returned success when the important contract is the resulting state.

## 6. Mapping historical scenarios to modern tests

| Historical scenario | Modern destination |
|---|---|
| Enum, numeric, integer, default, and required rules | Schema contract and validator unit tests |
| Cross-key dependency rules | Constraint and whole-snapshot validator tests |
| Invalid Set does not mutate state | Transaction/service atomicity tests |
| Related SetMany update | Modern transaction commit tests |
| Structured validation issues | Validator diagnostics contract tests |
| Invalid load does not partially apply | Persistence/service lifecycle integration tests |
| Valid load/save and typed read | Store and service integration tests |
| Invalid schema defaults/references | Schema registration contract tests |
| Batch/key events and revision consistency | Event/service observer contract tests |
| Observer exception isolation | Dedicated observer isolation/concurrency tests |

A migration is complete only when each retained behavior is asserted against the modern public API and the new test source is registered and classified. Merely translating names or making the archived source compile is not sufficient.

## 7. Archive policy

- Keep this source under `Tests/Legacy/Archive/` as historical material.
- Do not add it to `Tests/CMakeLists.txt`, register it with CTest, or count it as active coverage.
- Do not use its old API as the implementation model for new code.
- Do not move old assertions into a new test unchanged if they encode obsolete semantics; review each behavior against current contracts first.
- Preserve the archived source unless a separately reviewed repository decision authorizes its removal.
- Any modern replacement must be listed as Active or Legacy Compatibility Active in `Tests/TEST_MATRIX.md` and have a corresponding real CMake target/registration.
- Compatibility tests must use modern stores, schemas, and services to prove that supported historical data is accepted safely; archived test executables are not compatibility guarantees.

## 8. Execution and evidence requirements

A source file existing in the repository proves only that the source exists. A CMake declaration proves only that a target or test is configured. Neither proves that the test compiled or ran.

For every reported run, record:

- Exact configure/build command and generator.
- Compiler, toolchain, platform, and build configuration.
- Exact target or CTest selection.
- Exit status and actual test summary.
- Relevant logs for failures and skips.
- Whether the run exercised a real platform backend, a simulator, a source-level check, or a package consumer.

Do not claim concurrency, stress, crash recovery, security, Windows, Android, or device behavior unless a corresponding test actually ran in an environment capable of proving it. Static source checks and bridge parity checks must be labelled as such. Never weaken assertions or silently skip a scenario merely to obtain a green run.

## 9. Completion criteria for a modern replacement

The historical validation evidence can be considered superseded only when:

1. Every still-relevant historical behavior has a modern public-API assertion or an explicit documented reason for retirement.
2. Schema registration, primitive/structured validation, dependencies, contextual applicability, and diagnostics are covered.
3. Transactional atomicity and unchanged-state guarantees are covered.
4. Load/migration/persistence behavior is covered with failure paths, not only happy paths.
5. Observer/event behavior is covered independently, including exceptions and concurrency where promised.
6. Security and secret-handling claims are tested in their dedicated suites.
7. Tests are isolated, deterministic, and safe to run in parallel.
8. CMake targets and CTest registrations match the active rows in `TEST_MATRIX.md`.
9. The installed-package consumer continues to validate the public package boundary.
10. Actual test execution evidence is reported separately from source review and build configuration.

## 10. Explicit non-claims

This README does not assert that:

- the archived test source compiles against the current Configuration API;
- the archived executable is part of the current build;
- any test described here has been executed in this task;
- every capability listed as a desired contract is already implemented;
- all Configuration integration gaps are closed;
- reading this source and its related module files constitutes a complete reread of every file in GPlatform.

The purpose is to define a rigorous target and prevent historical test code from being mistaken for current product evidence.

---

**Maintainer rule:** modern behavior is defined by the current `GPlatform::Configuration` contracts and proven by active tests. The archive explains where some validation expectations came from; it does not define the present implementation.
