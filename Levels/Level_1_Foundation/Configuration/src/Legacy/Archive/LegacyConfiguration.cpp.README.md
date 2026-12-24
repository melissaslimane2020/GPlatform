# LegacyConfiguration.cpp — Architectural README

## 1. Purpose and status

`LegacyConfiguration.cpp` is a **retained compatibility translation unit** in the historical archive of the Level 1 Configuration system. Its correct long-term role is deliberately narrow: preserve a stable source-file location for downstream build manifests or historical references while directing all actual configuration behavior to the modern `GPlatform::Configuration` subsystem.

This file is not a second configuration engine, a supported public API, a migration framework, a persistence implementation, or a place to revive the former `GPlatform::Core` facade. The modern subsystem is the single source of truth for configuration parsing, validation, schema governance, profiles, layering, secret protection, persistence, recovery, diagnostics, and application.

This document specifies the intended architectural contract. It describes what this archived translation unit must mean and how it must be governed; it does not claim that every capability described here is implemented by this source file.

## 2. Architectural position

- **Level:** Level 1 — Foundation.
- **Subsystem:** Configuration.
- **Location:** `src/Legacy/Archive/`.
- **Role:** archived source-compatibility boundary; no independent runtime ownership.
- **Modern public namespace:** `GPlatform::Configuration`.
- **Modern public umbrella:** `GPlatform/Configuration/Configuration.hpp`.
- **Modern ownership:** `ConfigurationService`, `ConfigurationStore`, `ConfigurationDeserializer`, `ConfigurationSerializer`, schema/validation, migration, profiles, security, and recovery components.

The dependency direction is one-way: historical callers or build manifests may retain a reference to this translation unit, but modern Configuration components must never depend on it. It must not introduce a reverse dependency from the modern subsystem into `GPlatform::Core`.

## 3. Required behavior of this translation unit

The translation unit must remain minimal, deterministic, and safe to compile wherever the modern Configuration public interface is supported.

It may:

1. Include the canonical modern public header when a build manifest requires a translation unit at this path.
2. Contain a short comment explaining that the former implementation has been retired and naming the modern owner.
3. Provide only narrowly justified, source-level compatibility glue if a documented downstream build contract requires it and that glue delegates to the modern implementation without owning state or policy.
4. Be removed from active build manifests when downstream compatibility no longer requires it, with that removal documented and tested.

It must not:

- Reimplement parsing, serialization, validation, schema registration, layering, profiles, transactions, or persistence.
- Define duplicate configuration state, registries, global singletons, caches, locks, or lifecycle management.
- expose or restore old `GPlatform::Core` configuration classes as a supported product API.
- implement its own file format, checksum, backup rotation, atomic replacement, recovery, or secret encryption.
- infer whether a value is secret from key-name heuristics.
- log, print, serialize, or otherwise expose secret plaintext.
- silently repair malformed input, discard unknown values, or downgrade security failures.
- become an alternate path around authorization, schema validation, migration, or the modern service.
- be added to the modern library target merely to make archived sources compile.

If no downstream build contract needs this file, the preferred future state is to remove the translation unit and its manifest references in a separately reviewed change. Until then, keeping it inert is safer than restoring duplicate behavior.

## 4. Modern ownership and delegation contract

All real operations belong to the modern Configuration subsystem:

| Concern | Sole modern owner |
|---|---|
| Public API and lifecycle | `ConfigurationService` |
| Snapshot model and revision | `ConfigurationSnapshot` and service transaction rules |
| Parsing legacy representations | `ConfigurationDeserializer` and the supported store/import path |
| Current-format serialization | `ConfigurationSerializer` |
| Storage abstraction | `ConfigurationStore` implementations |
| Schema and validation | `ConfigurationSchema`, `ConfigurationValidator` |
| Version transitions | `ConfigurationMigration` and registered migration steps |
| Profiles and layer resolution | Modern profile and resolver components |
| Secret classification and protection | Schema sensitivity metadata and platform secret protectors |
| Atomic save, backups, recovery | Modern file store and recovery components |
| Diagnostics and audit | Modern diagnostics and audit components |

Any compatibility entry point retained elsewhere must delegate through these owners. It must preserve their result/error types and must not bypass validation, authorization, integrity checks, or transactional commit behavior.

## 5. Legacy data compatibility is not legacy C++ compatibility

Compatibility is a promise about **data that the modern subsystem can safely read**, not a promise that historical implementation classes remain callable.

The documented compatibility contract identifies support for:

- GPCS1 and GPCS2 snapshot envelopes.
- GPCS3 snapshots without the modern SHA-256 integrity trailer, which are rewritten into the current integrity-framed representation after a successful load.
- The historical `GPLATFORM_ATOMIC_V1` envelope, whose historical checksum is used only to validate that legacy envelope.
- Documented typed and key=value imports where the modern deserializer/import API explicitly accepts them.

The modern reader must identify the input format explicitly, validate its structural bounds and integrity rules, reject unsupported future versions, and produce a modern snapshot only after successful parsing and validation. A legacy checksum must never be misrepresented as equivalent to the current integrity mechanism.

A successful migration must preserve every supported setting's meaning, type, and value. Unknown or conflicting data must be handled according to an explicit migration policy and reported; it must never be silently discarded merely to make a migration succeed.

## 6. Migration and persistence invariants

A safe legacy load/migration pipeline must satisfy all of the following:

1. **Read without destructive mutation.** Read the original bytes and identify the format before attempting conversion.
2. **Bound untrusted input.** Enforce maximum file size, field/key length, nesting depth, collection count, and decoded payload size before allocating unbounded memory.
3. **Validate structure and integrity.** Reject truncated, malformed, ambiguous, checksum-invalid, or unsupported input.
4. **Build a candidate snapshot.** Parse and migrate into isolated candidate state; do not mutate the live service incrementally.
5. **Migrate sequentially.** Require a complete, deterministic migration path from the stored version to the target version. Each step must be explicit, repeatable, and independently testable.
6. **Validate the result.** Apply current schema, type, range, cross-field, profile, and policy checks before accepting the candidate.
7. **Preserve recovery material.** Retain the original or a verified backup until the new representation has been durably committed and can be reopened.
8. **Commit atomically.** Use the modern store's atomic replacement protocol, including unique temporary files, required flush/durability operations, and same-volume replacement semantics where applicable.
9. **Publish only committed state.** Update in-memory state and notify observers only after persistence and the relevant application transaction have succeeded.
10. **Be idempotent.** Reopening an already migrated file must not repeat destructive transformations or change values/revisions without cause.

A failed parse, migration, validation, backup, secret-protection, flush, or replacement must leave the last known-good configuration recoverable. Errors must identify the failing phase without including secret values or sensitive file contents.

## 7. Security and privacy contract

Legacy input is untrusted, even when it originates from a local file.

- Sensitivity must come from explicit schema metadata or an equally authoritative modern contract, never substring matching on key names.
- Plaintext legacy secrets must not be imported into a generic unprotected store. If the required platform protector or authorization context is unavailable, fail closed.
- Secret protection must use the modern platform-specific provider and versioned authenticated envelope. Windows and Android behavior must follow their respective approved platform contracts.
- Authentication and authorization must be checked at the modern service boundary for every privileged read or mutation.
- Secret values must be redacted from snapshots exposed to ordinary consumers, logs, diagnostics, audit records, errors, events, profile exports, and migration reports.
- Temporary plaintext buffers must have bounded lifetimes and be securely erased where the owning abstraction can guarantee it. Do not claim that erasure of one buffer clears copies held by callers, allocators, libraries, or the operating system.
- File and directory permissions must be restrictive and verified by the modern persistence implementation. A permissions failure is a security failure, not a warning to ignore.
- Do not weaken access controls to make an old file readable. Require an explicit, separately authorized recovery/import workflow where ownership or identity has changed.

The archived translation unit must not contain cryptographic code, secret heuristics, credentials, or platform-specific security policy.

## 8. Concurrency, lifecycle, and failure behavior

The legacy archive must own no mutable process-wide state. It must not introduce locks, background workers, watchers, callbacks, or file handles.

The modern migration and persistence path must define behavior for concurrent readers and writers, concurrent saves, process termination, power loss, stale revisions, and cross-process access. A save must be serialized or protected by an explicit conflict protocol. Temporary artifacts must be uniquely named and cleaned up safely without deleting another process's work.

Observer callbacks must run outside internal state locks. No observer may see a partially migrated snapshot. A conflict or stale revision must be surfaced as a conflict rather than overwritten silently.

## 9. Error and diagnostics requirements

The modern owner must return typed, actionable failures for at least:

- unsupported or future format/version;
- malformed, truncated, oversized, or integrity-invalid input;
- missing migration step or failed migration step;
- schema/type/range/cross-field validation failure;
- secret detected without an approved protection path;
- authorization or platform-protector failure;
- backup, temporary-file, flush, replacement, or recovery failure;
- revision conflict or concurrent modification.

Diagnostics may include format identifiers, phase names, safe error codes, version numbers, and non-sensitive counts. They must not include plaintext secret values, protected payloads, raw credential-bearing lines, or unredacted snapshots.

## 10. Testing and acceptance requirements

Tests must exercise the modern public API and modern build target. Archived tests are historical evidence only; they are not active product coverage.

The acceptance suite for legacy compatibility should include:

| Area | Required evidence |
|---|---|
| Format compatibility | Valid fixtures for every explicitly supported historical representation |
| Negative parsing | Truncation, malformed headers, invalid lengths, duplicate/ambiguous fields, corrupt checksums, unsupported future versions |
| Semantic preservation | Exact key/type/value preservation and stable round-trip after conversion |
| Migration graph | Missing step, failing step, sequential multi-version path, newer-than-target input |
| Idempotence | Repeated load produces no unintended rewrite or semantic drift |
| Secrets | Plaintext secret rejection, protected secret migration, wrong identity/key, tampered envelope, redaction in every output path |
| Atomicity | Failure injection before/after temp creation, write, flush, backup, replace, and directory durability steps |
| Recovery | Process interruption and restart at each persistence boundary; original or committed file remains recoverable |
| Concurrency | Concurrent load/save, competing writers, stale revision, unique temporary paths, cross-process conflict behavior |
| Permissions | Restrictive file and directory permissions on each supported platform |
| Integration | Modern service, store, deserializer, schema, migration, and recovery components used together |
| Package/build | Supported Windows and Android builds and installed-package consumer coverage |

Tests must assert observable outcomes and preserved data, not merely that a function returned success or that a test source file exists. Build/test claims must be limited to configurations actually executed.

## 11. Build and packaging rules

The archived source and archived tests must remain excluded from the active `GPlatformConfiguration` source list unless a reviewed compatibility requirement explicitly changes that policy. The modern target must compile only the modern implementation and platform backends selected by its build configuration.

If a future change reintroduces any compatibility glue, it must:

1. document the concrete downstream consumer and required symbol/behavior;
2. use only modern public API types and ownership;
3. avoid adding old implementation dependencies;
4. prove there is no duplicate state or alternate persistence/security path;
5. update build manifests and package-consumer coverage;
6. validate supported Windows and Android configurations;
7. update the legacy compatibility contract and active test matrix in the same change.

## 12. Change-control checklist

Before modifying this file or its status, reviewers must answer:

- Is this change required by a real downstream source/build compatibility contract?
- Can the requirement be met by the modern public API without retaining this translation unit?
- Does the change introduce any duplicate owner, state, parser, serializer, or security decision?
- Does it preserve the one-way dependency from archive to modern subsystem?
- Are data compatibility and C++ source compatibility being kept distinct?
- Are failure, security, migration, and recovery paths tested through the modern API?
- Are documentation, CMake classification, and `Tests/TEST_MATRIX.md` consistent?
- Have only actually executed builds and tests been reported?

A change that cannot answer these questions must not turn the archive into a second implementation.

## 13. Related authoritative documentation

- `../../../README.md` — Configuration subsystem's product-level architecture and intended capabilities.
- `../../../Documentation/LEGACY_COMPATIBILITY.md` — exact legacy data compatibility and archive policy.
- `../../../Documentation/TECHNICAL_CONTRACTS.md` — cross-component technical invariants.
- `../../../Tests/Legacy/README.md` — archived test classification and modern replacement ownership.
- `../../../Tests/TEST_MATRIX.md` — active verification classification.
- `../../../CMakeLists.txt` — active library source and test composition.

## 14. Final architectural rule

**There must be exactly one Configuration implementation in GPlatform.** `LegacyConfiguration.cpp` exists only as an inert historical compatibility boundary while required by downstream build manifests. All supported behavior, data migration, persistence, security, recovery, and verification belong to the modern `GPlatform::Configuration` subsystem. Keeping this boundary small is a correctness, security, and maintainability requirement—not an unfinished invitation to recreate the old engine.
