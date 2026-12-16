# GPlatform Configuration System — Official Architecture, Audit, and Master Plan

**Status:** Architecture and implementation roadmap  
**Owning level:** Level 1 — Foundation  
**Canonical module:** `Levels/Level_1_Foundation/Configuration/`  
**Public C++ namespace:** `GPlatform::Configuration`  
**Current declared package:** `GPlatform::Configuration`  
**Document intent:** Define the system's official scope, record the current repository evidence, identify gaps, and establish the target architecture and delivery gates. This document is not evidence that proposed features have already been implemented.

---

## 1. Executive definition

The GPlatform Configuration System is the authoritative, typed, validated, versioned, and observable configuration capability for the entire GPlatform platform.

It owns the lifecycle of non-secret configuration data:

1. Discover configuration sources and their precedence.
2. Parse source data into typed values.
3. Validate values against versioned schemas and platform capabilities.
4. Resolve the effective configuration for a project, user, workspace, profile, and runtime.
5. Publish immutable, revisioned snapshots to consumers.
6. Apply updates transactionally, with conflict detection and controlled hot reload.
7. Persist changes safely and recover from interrupted or corrupt writes.
8. Migrate old configuration formats and schema versions without silently losing user data.
9. Notify dependent systems about effective changes.
10. Expose diagnostics, provenance, audit events, and safe administrative tools.
11. Delegate secret material to operating-system or approved external secret stores; never treat ordinary configuration files as a secret vault.

This is foundational infrastructure. Higher levels must consume its public contracts instead of creating competing settings stores, ad-hoc parsers, or unrelated persistence paths for settings that belong to this system.

### Non-goals

The Configuration System is not:

- A general-purpose database or asset database.
- A replacement for the Asset, Project, User Account, or Plugin systems.
- A secret vault implemented by encrypting arbitrary configuration files with custom cryptography.
- A remote feature-flag service, cloud control plane, or distributed consensus system by default.
- A mechanism for allowing arbitrary plugins to mutate security-sensitive settings.
- A substitute for runtime validation of external input at the point where that input is used.

External services may provide configuration sources through explicit adapters, but ownership and effective-value resolution remain governed by this module's contracts.

---

## 2. Architectural position inside GPlatform

### 2.1 Level ownership

Configuration belongs exclusively to:

`Levels/Level_1_Foundation/Configuration/`

All future implementation files, platform adapters, schemas, migrations, tests, tools, examples, and documentation that belong to this system must remain inside this module. Do not create a second authoritative Configuration implementation elsewhere in the repository.

Repository-wide build infrastructure may remain at the repository root, but the Configuration implementation and its module-owned contracts stay here.

### 2.2 Dependency direction

- Level 1 Configuration must not depend on higher-level systems such as Editor, Renderer, Project UI, or Character Creator.
- It may compose with other Level 1 systems only through documented, acyclic public contracts.
- Higher levels consume Configuration APIs; they must not reverse this dependency.
- A lower-level contract change can directly affect every higher-level consumer using it. Changes therefore require compatibility notes, migration guidance, consumer impact analysis, and evidence.
- Platform-specific code is isolated behind Configuration-owned interfaces. Platform implementations must not leak operating-system APIs into public cross-platform headers.

### 2.3 Expected consumers

Examples of higher-level consumers include:

- Runtime and startup orchestration: boot mode, feature policies, runtime limits.
- Job System: worker policy, queue limits, scheduling preferences.
- Memory Resources: budgets and allocation policies.
- Event Bus: queue capacity and delivery policy.
- Rendering: backend selection, quality presets, display and shader options.
- Audio and video: device preferences, quality, export presets.
- Project and asset systems: project-scoped paths, import/export policies, cache settings.
- Editor and Character Creator: workspace preferences, tool state, autosave policy.
- Diagnostics and profiling: log levels, trace sampling, retention policy.
- Plugin and extension hosts: declared plugin preferences subject to permission and trust policy.

These are examples of consumers, not a claim that every integration is already implemented.

---

## 3. What currently exists in the repository

The audit below is based on the source tree and file contents at the time this document was written. It is a static source review; it does not claim a successful build, test run, runtime integration, or platform validation.

### 3.1 Existing public API and implementation areas

| Area | Current repository evidence | Assessment |
|---|---|---|
| Typed values | `ConfigurationValue` supports null, bool, signed integer, double, string, array, and object variants | Useful foundation; serialization does not yet round-trip every supported type |
| Paths | `ConfigurationPath` parses dotted paths | Basic path contract exists |
| Schema | `ConfigurationSchema`, `ConfigurationRule` | Basic type, required, default, minimum, maximum rules |
| Validation | `ConfigurationValidator` | Basic validation only |
| Service | `ConfigurationService` | In-memory state, schema, snapshots, transactions, store and watcher references |
| Transactions | `ConfigurationTransaction` | Collects writes; no base-revision conflict contract is currently visible |
| Snapshots | `ConfigurationSnapshot` | Carries revision and values in memory |
| Layers | `ConfigurationLayer`, `ConfigurationResolver` | Simple map-backed layers and reverse-order lookup |
| Persistence | `FileConfigurationStore`, `MemoryConfigurationStore` | Basic store interface and implementations |
| Serialization | `ConfigurationSerializer`, `ConfigurationDeserializer` | Custom scalar key/value format |
| Recovery | `ConfigurationRecovery` | Tries primary then backup if data parses |
| Profiles | `ConfigurationProfileManager` and four `.cfg` profile files | Basic in-memory profile registry and legacy-looking profile data |
| Migration | `ConfigurationMigration` | Sequential callback map exists as a header-level abstraction |
| Notifications | `ConfigurationWatcher` | Subscription IDs, callback copy, invocation outside watcher lock |
| Diagnostics | `ConfigurationDiagnostics` | Basic counters and last error |
| Secret boundary | `ConfigurationSecretProtector` | Platform abstraction exists |
| Windows secret adapter | `DPAPISecretProtector.cpp` | Windows DPAPI primitive is present |
| Linux/macOS/Android secret adapters | Platform source files | Explicit fail-closed implementations; native secure-store integration is not complete |
| Build/package | Standalone CMake target and install/export declarations | Module is independently described; repository-root integration is not established by this module's README |
| Tests | One small new-API unit source plus older legacy-named tests and test documentation | Current CMake test path does not match the actual new-API test filename |

### 3.2 Current public files

The public include directory is:

`include/GPlatform/Configuration/`

It currently contains public contracts for values, paths, schemas, validation, service, transactions, snapshots, stores, serialization/deserialization, layers, resolution, profiles, migration, recovery, watchers, diagnostics, errors, results, versions, and secret protection.

The current implementation source is under `src/`, including Core, Values, Schema, Validation, Serialization, Persistence, Transactions, Recovery, Diagnostics, Security, and Platform directories.

### 3.3 Existing profile files

The repository currently contains:

- `Profiles/Development.cfg`
- `Profiles/Editor.cfg`
- `Profiles/Player.cfg`
- `Profiles/Production.cfg`

They describe runtime, renderer, editor, job, and memory settings. Their current text syntax is not the same as the typed scalar serialization syntax expected by the new deserializer. They must not be represented as proven compatible with the new ConfigurationService until a dedicated profile parser/importer and integration tests exist.

---

## 4. Confirmed gaps and risks from the static audit

The following are concrete source-level observations, not hypothetical feature requests.

### 4.1 Build and test wiring

**Observed:** `Tests/CMakeLists.txt` declares the source `Unit/ConfigurationTests.cpp`, while the tree contains `Tests/Unit/onfigurationTests.cpp`.

**Impact:** enabling `GPLATFORM_CONFIGURATION_BUILD_TESTS` is expected to fail at test target generation/build because the declared source path does not exist.

**Required action:** choose the canonical filename `Tests/Unit/ConfigurationServiceTests.cpp`, update CMake, and add focused test executables or a test framework target. Do not rename or delete the existing legacy test sources until their consumers and historical purpose have been reviewed.

The legacy-named test files under `Tests/Unit`, `Tests/Security`, and `Tests/Integration` are not listed in the current `Tests/CMakeLists.txt`. Their presence is not evidence that CMake executes them.

### 4.2 Two generations of configuration implementation

**Observed:** the module contains both the newer `GPlatform::Configuration` API and files named `LegacyConfiguration.cpp`, `LegacyAtomicConfigurationStore.cpp`, `LegacyConfigurationProfiles.cpp`, and `LegacyConfigurationSecurity.cpp`, which include older `GPlatform/Core` contracts.

**Impact:** the ownership boundary between the new API and old implementation is not sufficiently explicit. Similar concepts can drift, and future developers may accidentally compile or integrate two competing sources of truth.

**Required action:** create a migration inventory. For every legacy source/header/test, record its current consumers, unique behavior, migration destination, and retirement condition. Preserve required behavior in the new API before removing or archiving legacy code. Do not compile both generations into one public product accidentally.

### 4.3 Serialization does not round-trip all declared value types

**Observed:** `ConfigurationValue` declares arrays and objects. The serializer emits an `x:` representation for values outside its scalar cases, while the deserializer rejects unsupported serialized values.

**Impact:** a value accepted in memory may fail to load after being saved. This violates the fundamental persistence contract.

**Required action:** implement and test complete serialization/deserialization for every supported type, or reject unsupported values before committing/saving. The preferred target is a standard, versioned structured format with nested arrays and objects.

Also verify numeric fidelity: the current use of `std::to_string(double)` can lose precision, and deserialization must reject non-finite values and malformed numeric tokens.

### 4.4 Parser hardening and input limits

**Observed:** the current parser inserts entries with map `emplace`, which does not report duplicate keys as an error. Invalid escape sequences are not handled as a strict parse failure. The file-loading path reads the complete file without an explicit configured size limit.

**Impact:** ambiguous configuration, silent data loss, resource exhaustion, and difficult diagnosis of malformed files.

**Required action:** strict duplicate-key rejection, strict escape handling, path/key validation, UTF-8 policy, explicit file/entry/string/depth limits, and structured diagnostics with line and key locations.

### 4.5 Schema expressiveness and validation

**Observed:** current rules cover expected type, required, default, minimum, and maximum. The validator does not currently expose a complete cross-field constraint system, enum constraints, string length/pattern rules, deprecation policy, or platform capability validation in the new API.

**Impact:** settings that are individually valid can still be invalid together. A setting may also be syntactically valid but impossible on the active platform/device.

**Required action:** add a versioned schema registry, reusable constraint validators, cross-key rules, enum/range/string rules, deprecation metadata, capability checks, and actionable validation reports.

The existing JSON Schema file is not evidence that the C++ service currently parses or evaluates JSON Schema. A real parser/validator adapter and contract tests are needed before claiming runtime JSON Schema support.

### 4.6 Transactions and concurrency

**Observed:** snapshots have a revision, but transactions do not visibly capture a base revision and `Commit` does not perform optimistic conflict detection. Schema definition and service mutation also need a documented synchronization contract.

**Impact:** concurrent clients can overwrite a newer value based on stale assumptions; readers may not know which revision they observed.

**Required action:** transactions must declare their base revision or explicit conflict policy. Commit must validate the full candidate state, detect conflicts, atomically publish a new immutable revision, and return a structured conflict report. Define synchronization for schema registration, profile activation, loading, and shutdown.

### 4.7 Layer resolution is not a complete effective-configuration pipeline

**Observed:** `ConfigurationResolver` stores non-owning provider pointers and returns the first matching value from the last-added provider. It is not visibly integrated into `ConfigurationService`, and layer identity, provenance, validation, source failure, and lifetime are not represented in its public contract.

**Impact:** consumers may read raw layers rather than a single validated effective snapshot; dangling provider references and undocumented precedence are possible.

**Required action:** use named, owned or lifetime-safe providers, explicit precedence metadata, deterministic merge semantics, per-key provenance, schema validation after resolution, and atomic publication of the resolved snapshot.

### 4.8 Profiles are not a complete profile lifecycle

**Observed:** the current profile manager is a simple in-memory map. The `.cfg` files use a syntax that does not match the new typed serializer/deserializer. The current manager is not visibly integrated with the service, resolver, migration, or persistence lifecycle.

**Impact:** profile files cannot be assumed to load through the new file store, and switching a profile cannot yet be treated as a fully transactional system-wide operation.

**Required action:** implement profile discovery, schema validation, inheritance/overlay rules, activation preview, atomic activation, profile identity, profile migration, export/import, and rollback to the previous effective snapshot.

### 4.9 Migration is not integrated into persistence

**Observed:** a migration callback abstraction exists, but the current snapshot does not visibly carry a persisted schema version, and the file store does not invoke a migration pipeline as part of loading.

**Impact:** older user configuration may not be upgraded deterministically or safely.

**Required action:** persist format version and schema version; run ordered migrations on a candidate snapshot; validate after every migration or at defined migration boundaries; write a new generation only after successful validation; preserve the original until the new generation is safely committed.

### 4.10 Persistence and crash recovery

**Observed:** `FileConfigurationStore` writes to a fixed `.tmp` path and renames it. The standalone `AtomicFileWriter` source is not called by this store. The store does not visibly create parent directories, maintain a verified backup generation, or implement a durable cross-process locking protocol. The separate recovery implementation checks whether primary or backup data parses, but does not verify a cryptographic checksum or validate against a versioned schema itself.

**Impact:** concurrent writers, interrupted writes, replacement semantics on different operating systems, and corruption recovery need stronger guarantees.

**Required action:** use unique same-directory temporary files, flush data and required metadata according to platform guarantees, use platform-correct atomic replacement, maintain a verified backup/generation strategy, detect stale writers, enforce bounded reads, and report exactly which recovery path was used. A checksum detects accidental corruption; it is not a substitute for authentication against malicious tampering.

### 4.11 Secret storage is a boundary, not a completed cross-platform feature

**Observed:** Windows uses a DPAPI primitive. Linux, macOS, and Android adapters deliberately return failure until native integrations are supplied. The new service/store path does not visibly provide an end-to-end secret lifecycle that keeps secret values out of ordinary settings serialization.

**Impact:** a public protector interface alone does not mean secrets are safely stored on all platforms.

**Required action:** define a separate secret reference/value type and secret-store interface. Integrate Windows DPAPI, macOS Keychain, Linux Secret Service (or an explicitly selected supported provider), and Android Keystore through platform-owned adapters. If a secure provider is unavailable, secret operations must fail closed. Do not silently fall back to plaintext or home-grown cryptography.

### 4.12 Platform configuration paths

**Observed:** a Windows path source exists, but a complete, public, cross-platform path provider contract is not evident in the current public API. The module does not yet document a unified separation between configuration, state, cache, logs, and secret-store locations on every platform.

**Required action:** add platform path providers:
- Windows: user and machine application-data locations with correct ACL expectations.
- macOS: Application Support and Keychain integration.
- Linux: XDG configuration, state, cache, and runtime directories.
- Android: application-scoped internal storage and Android Keystore integration.

Never assume the process working directory is a safe or stable configuration location.

### 4.13 Watcher lifecycle and consumer safety

**Observed:** callbacks are copied and called outside the watcher lock, which is a useful foundation. However, the API has no visible RAII subscription token, event filtering, coalescing/debounce contract, delivery executor, or explicit shutdown/lifetime contract.

**Required action:** add scoped subscriptions, cancellation guarantees, event filters, revision ordering, optional coalescing, bounded asynchronous delivery where needed, callback-failure diagnostics, and a rule that callbacks cannot deadlock or re-enter partially committed state.

### 4.14 Documentation drift

**Observed:** `ARCHITECTURE_FILE_MAP.md` refers to paths such as lower-case `tests`, `schemas`, `tools`, and `storage` that do not match the current capitalized or differently located repository paths. The README also describes some capabilities more broadly than the current new-API integration demonstrates.

**Required action:** update the file map after implementation changes, distinguish public API from legacy code, and label each feature as implemented, partial, planned, or unsupported per platform.

---

## 5. Target professional architecture

The target design is a modular pipeline with strict boundaries. It must not become a monolithic class that owns parsing, disk I/O, secret management, profile logic, and notification scheduling.

### 5.1 Target data flow

```text
Platform Paths / Defaults / Environment / CLI / Project / User / Workspace / Profile
                                  |
                                  v
                         Configuration Sources
                                  |
                                  v
                       Parsers + Format Adapters
                                  |
                                  v
                     Version Detection + Migration
                                  |
                                  v
                    Typed Value Tree + Provenance
                                  |
                                  v
                     Layer Merge / Resolver
                                  |
                                  v
                   Schema + Cross-Field Validation
                                  |
                                  v
                 Immutable Effective Configuration
                                  |
                     Revisioned Snapshot Store
                         /              \
                        v                v
               Consumer Read API    Change Event Stream
                        |                |
                        v                v
                Higher GPlatform    Safe Hot Reload
                    Systems
                                  |
                                  v
                  Persistence / Backup / Recovery
                                  |
                                  v
                    Diagnostics + Audit Metadata

       Secret References ----------------> Secret Store Adapters
       (never ordinary plaintext config)   (OS-backed, fail closed)
```

### 5.2 Required architectural modules

1. **Configuration Core** — typed values, keys, immutable snapshots, revisions, result/error types.
2. **Schema Registry** — versioned schemas, defaults, constraints, deprecation and ownership metadata.
3. **Validation Engine** — type/range/enum/string checks, cross-field rules, platform capability checks.
4. **Source Providers** — defaults, machine, environment, command line, project, user, workspace, profile, session.
5. **Layer Resolver** — deterministic precedence, merge rules, provenance, source diagnostics.
6. **Transaction Engine** — base revision, conflict detection, candidate validation, atomic publication.
7. **Serialization Adapters** — canonical structured format, strict parser, legacy importer/exporter.
8. **Persistence Engine** — file and memory stores, atomic replacement, generation metadata, backup, locking.
9. **Migration Engine** — ordered version transitions, migration report, safe rollback strategy.
10. **Profile Manager** — profile catalogue, inheritance, validation, activation, import/export.
11. **Platform Paths** — platform-correct configuration/state/cache locations.
12. **Secret Store** — platform credential adapters and secret references, separate from ordinary values.
13. **Change Notification** — scoped subscriptions, revisioned events, filters and delivery policy.
14. **Diagnostics and Audit** — safe errors, provenance, recovery reports, redaction and operational counters.
15. **Developer Tools** — offline validator, schema inspection, diff, explain/provenance and migration preview.
16. **Integration Adapters** — narrow, versioned adapters for consumers in higher levels.

Each module must have a single responsibility and public contract. Internal implementation headers must not leak into consumers.

---

## 6. Effective configuration precedence

The final precedence must be explicit, stable, testable, and documented. Recommended default order from lowest to highest:

1. Built-in defaults.
2. Machine or installation policy.
3. Environment-specific defaults.
4. Environment variables.
5. Project configuration.
6. User configuration.
7. Workspace configuration.
8. Active profile overlay.
9. Session overrides.
10. Explicit command-line overrides.

Higher entries override lower entries only where the schema allows overriding. Security policy and administrator-enforced restrictions are not ordinary user-overridable values; they must be represented as enforced policy constraints.

The resolver must support:
- Per-key provenance (which source supplied the effective value).
- Explicit deletion/tombstone semantics.
- Merge policies for objects and arrays (replace, append, keyed merge) declared by schema, never guessed.
- Reproducible resolution for the same inputs.
- A preview/explain API showing why a value won.
- Revalidation of the complete effective result before publication.

Do not use insertion order or incidental container iteration as an undocumented precedence rule.

---

## 7. Canonical data and schema strategy

### 7.1 Typed values

Retain the current value model as a starting point, but define exact behavior for:
- Null / absent / explicit deletion.
- Boolean, signed and unsigned integer policy, finite floating point, string.
- Arrays and nested objects.
- UTF-8 and normalization policy.
- Numeric range and precision.
- Maximum nesting depth and collection sizes.
- Stable equality and deterministic serialization.

If a type is not supported by the canonical serializer, the service must reject it before commit or persistence. It must never save a value that it cannot reload.

### 7.2 Canonical on-disk format

**Recommended direction:** use a standard, versioned JSON document for the canonical interchange and persistence format, aligned with the existing JSON Schema direction. Use a well-maintained parser and validator adapter rather than expanding the custom scalar parser into an undocumented general-purpose format.

Every persisted document should include:
- Format identifier.
- Format version.
- Schema identifier and schema version.
- Application/project identity where appropriate.
- Optional generation/revision metadata.
- Configuration values.
- Optional non-sensitive provenance metadata.

The format must be deterministic where practical. Define unknown-field policy, duplicate-key policy, UTF-8 handling, numeric fidelity, maximum file size, and compatibility behavior.

The existing `.cfg` format should remain a supported legacy import format only for as long as compatibility requires it. Provide explicit conversion and migration reports. Do not silently reinterpret legacy files as the new format.

### 7.3 Schema capabilities

The target schema registry should support:
- Type and required constraints.
- Defaults and default provenance.
- Numeric minimum/maximum and exclusive bounds.
- String length, pattern and allowed values.
- Array item schemas, uniqueness and size bounds.
- Nested object schemas and unknown-key policy.
- Cross-field and conditional validation.
- Platform/device capability requirements.
- Deprecation, replacement key, and removal version.
- Sensitivity classification and secret-reference rules.
- Mutability class: startup-only, restart-required, hot-reloadable, or read-only.
- Ownership metadata: system, subsystem, and responsible module.
- Documentation, units, and safe example values.

Schema validation must produce machine-readable issue codes and human-readable messages with a key path and source provenance.

---

## 8. Transaction and snapshot contract

The target service must provide immutable snapshots and atomic publication.

A transaction must:
1. Capture the base revision.
2. Stage changes without mutating published state.
3. Resolve the candidate effective state.
4. Validate all affected keys and cross-key constraints.
5. Detect a revision conflict or apply an explicitly selected merge policy.
6. Run registered prepare/apply checks for consumers that require them.
7. Persist according to the declared commit policy.
8. Publish one new revision atomically.
9. Emit one revisioned change set after publication.
10. Return a structured commit result.

Required policies:
- No partial publication.
- No callbacks while holding internal state locks.
- No stale write silently overwriting a newer revision.
- Explicit distinction between memory-only, durable, and staged changes.
- Clear behavior when disk persistence succeeds but a consumer apply hook fails, or vice versa.
- A documented rollback/compensation model for runtime changes that cannot be applied atomically by the operating system or hardware.

Consumers must be able to acquire a consistent snapshot without holding a lock while performing long rendering, audio, or job operations.

---

## 9. Persistence, recovery, and durability

The persistence layer must define a platform-neutral contract and platform-specific implementation details.

### 9.1 Required write protocol

- Validate the candidate snapshot before disk I/O.
- Create the parent directory using the platform path provider.
- Apply restrictive permissions where appropriate.
- Write to a unique temporary file in the same directory as the target.
- Check all write and flush errors.
- Flush file contents and required directory metadata according to platform guarantees.
- Replace the target using platform-correct atomic replacement semantics.
- Retain a verified previous generation or backup according to policy.
- Clean up abandoned temporary files safely.
- Coordinate concurrent processes or explicitly reject unsupported multi-process writes.
- Never report success until the declared durability level has been met.

### 9.2 Recovery protocol

On load:
1. Discover candidate generations.
2. Enforce file size and format limits.
3. Verify integrity metadata.
4. Parse strictly.
5. Detect format/schema version.
6. Migrate a copy in memory.
7. Validate the migrated result.
8. Select the newest valid generation according to the generation protocol.
9. Report whether primary, backup, or recovery generation was selected.
10. Repair the primary only through a safe, explicit recovery write.

A parseable file is not necessarily a valid configuration. Recovery must include schema and migration validation.

### 9.3 Integrity and threat boundaries

Checksums can detect accidental corruption but do not authenticate a file against a malicious writer. If tamper resistance is required, use a threat-modelled authenticated mechanism and protect its key outside the ordinary configuration file.

---

## 10. Secret management and security model

Ordinary configuration and secret material are separate domains.

### 10.1 Required design

- Configuration may contain a typed secret reference, not a plaintext credential.
- Secret material is obtained through a dedicated secret-store API.
- The secret store exposes least-privilege read/write/delete/rotate operations.
- Every secret has an owner, purpose, scope, and lifecycle policy.
- Access and rotation events are auditable without logging secret contents.
- Secrets are redacted from validation errors, diffs, diagnostics, crash reports, and telemetry.
- Temporary plaintext buffers are minimized and cleared where the language/runtime makes that guarantee meaningful.
- No plaintext fallback and no custom cryptographic algorithm.
- Provider absence or decryption failure is an explicit error, not a silent fallback.

### 10.2 Platform adapter roadmap

| Platform | Target secure facility | Current repository status |
|---|---|---|
| Windows | DPAPI with explicit user/machine scope and documented recovery expectations | DPAPI primitive present |
| macOS | Keychain Services | Not integrated; current adapter fails closed |
| Linux | Secret Service API / selected supported credential provider | Not integrated; current adapter fails closed |
| Android | Android Keystore via a native/JNI bridge with app-scoped key lifecycle | Not integrated; current adapter fails closed |

A platform adapter must be tested on the actual platform. A successful desktop build does not validate Android Keystore, Keychain, or Secret Service behavior.

### 10.3 Security testing

Include tests for:
- Secret redaction from logs and diagnostics.
- Unsupported provider fail-closed behavior.
- Invalid ciphertext and authentication failure.
- Key rotation and credential replacement.
- Permission and ownership checks.
- No secret leakage through serializer, backup, diff, export, or telemetry.
- Malformed and oversized input.
- Path traversal and unsafe symlink handling where applicable.

---

## 11. Platform paths and source providers

Add a public platform-path contract returning distinct locations for:
- User configuration.
- Project configuration.
- Machine/installation policy.
- Persistent state and migration reports.
- Cache and temporary data.
- Logs/diagnostic artifacts.
- Secret provider access (not a plaintext file path).

Expected platform conventions:
- Windows known folders and application data locations.
- macOS Application Support and Keychain.
- Linux XDG configuration, state, cache and runtime locations.
- Android application-scoped internal storage and Android Keystore.

The platform provider must:
- Return normalized absolute paths.
- Create directories only when requested by the caller.
- Report permission and unavailable-storage failures.
- Avoid current-working-directory assumptions.
- Respect portable/project-local mode only when explicitly enabled.
- Prevent path traversal outside the declared project/configuration root.

Source providers should be independently testable and include:
- Built-in defaults.
- Environment variables with an explicit prefix and parsing policy.
- Command-line overrides.
- Machine policy.
- Project and user files.
- Workspace state.
- Profiles.
- Session overrides.

Remote configuration must be a separate opt-in provider with authentication, trust, caching, expiry, signature/integrity, offline behavior, and policy controls. It must not be silently enabled by the base Configuration service.

---

## 12. Profiles and hot reload

### 12.1 Profile lifecycle

A profile is a named, versioned overlay with:
- Stable profile ID and display name.
- Schema compatibility range.
- Optional parent profile.
- Declared overlay/merge policy.
- Validation report.
- Source and ownership metadata.
- Import/export format.
- Activation and rollback history.

Switching a profile must be a transaction:
1. Resolve the candidate profile.
2. Validate it with the current base layers.
3. Show a diff/preview if requested.
4. Ask consumers to prepare changes.
5. Publish the new effective snapshot only after successful preparation.
6. Notify consumers with a revisioned change set.
7. Roll back or compensate if a required consumer cannot apply the new state.

### 12.2 Hot reload classes

Every setting must declare one of:
- `HotReloadable`
- `RestartRequired`
- `StartupOnly`
- `ReadOnlyRuntime`

Hot reload must never mutate a setting while a consumer is using an incompatible resource state. Renderer/device changes, thread-pool resizing, memory budgets, and security policies require consumer-specific prepare/apply/rollback contracts.

---

## 13. Notifications, diagnostics, and audit

### 13.1 Notifications

The target notification contract should include:
- Scoped RAII subscription tokens.
- Explicit unsubscribe and shutdown guarantees.
- Key/path filters.
- Old and new values with sensitivity redaction.
- Source provenance and revision.
- Deterministic event ordering.
- Optional coalescing for high-frequency updates.
- Configurable synchronous/asynchronous delivery.
- Callback exception reporting without breaking other subscribers.
- No callback invocation while holding Configuration internal locks.

### 13.2 Diagnostics

Expose safe structured diagnostics:
- Current effective revision.
- Loaded source list and precedence.
- Per-key provenance.
- Validation issue codes.
- Migration history and report.
- Persistence generation and last durable save.
- Recovery source and reason.
- Provider availability by platform.
- Rejected transaction and conflict counts.
- Watcher delivery failures.
- Parse/validation/persistence duration and size counters.

Never expose plaintext secret values or secret-bearing serialized payloads in diagnostic snapshots.

### 13.3 Explain and diff tools

Provide developer APIs and offline tools to:
- Explain why a key has its effective value.
- Show which layer overrides another.
- Diff two snapshots with sensitive values redacted.
- Validate a file against a schema.
- Preview a migration without writing.
- Inspect schema ownership and deprecation.
- Report unsupported keys and platform-specific settings.

---

## 14. Recommended module file layout

The following is the target organization. Existing files should be reused where appropriate; new files are proposed work, not files claimed to exist today.

```text
Configuration/
├── README.md
├── ARCHITECTURE.md
├── ARCHITECTURE_FILE_MAP.md
├── CHANGELOG.md
├── CONFIGURATION_SYSTEM_MASTER_PLAN.md
├── CMakeLists.txt
├── cmake/
│   ├── GPlatformConfigurationConfig.cmake.in
│   ├── GPlatformConfigurationVersion.cmake.in
│   └── tools/
│       ├── gplatform-config-validate.py
│       ├── gplatform-config-diff.py
│       └── gplatform-config-explain.py
├── include/GPlatform/Configuration/
│   ├── Configuration.hpp
│   ├── ConfigurationService.hpp
│   ├── ConfigurationValue.hpp
│   ├── ConfigurationPath.hpp
│   ├── ConfigurationSnapshot.hpp
│   ├── ConfigurationTransaction.hpp
│   ├── ConfigurationResult.hpp
│   ├── ConfigurationError.hpp
│   ├── ConfigurationSchema.hpp
│   ├── ConfigurationSchemaRegistry.hpp
│   ├── ConfigurationValidator.hpp
│   ├── ConfigurationConstraint.hpp
│   ├── ConfigurationProvider.hpp
│   ├── ConfigurationLayer.hpp
│   ├── ConfigurationResolver.hpp
│   ├── ConfigurationProvenance.hpp
│   ├── ConfigurationSource.hpp
│   ├── ConfigurationProfile.hpp
│   ├── ConfigurationProfileManager.hpp
│   ├── ConfigurationMigration.hpp
│   ├── ConfigurationStore.hpp
│   ├── ConfigurationRecovery.hpp
│   ├── ConfigurationWatcher.hpp
│   ├── ConfigurationSubscription.hpp
│   ├── ConfigurationDiagnostics.hpp
│   ├── ConfigurationPlatformPaths.hpp
│   ├── ConfigurationSecretStore.hpp
│   └── ConfigurationVersion.hpp
├── src/
│   ├── Core/
│   ├── Values/
│   ├── Schema/
│   ├── Validation/
│   ├── Sources/
│   ├── Layers/
│   ├── Transactions/
│   ├── Serialization/
│   │   ├── Json/
│   │   └── LegacyCfg/
│   ├── Persistence/
│   ├── Recovery/
│   ├── Migration/
│   ├── Profiles/
│   ├── Notifications/
│   ├── Diagnostics/
│   ├── Security/
│   └── Platform/
│       ├── Windows/
│       ├── Linux/
│       ├── macOS/
│       └── Android/
├── Schemas/
│   ├── configuration.schema.json
│   └── profiles.schema.json
├── Profiles/
│   ├── Development.json
│   ├── Editor.json
│   ├── Player.json
│   └── Production.json
├── Documentation/
│   ├── SECURITY.md
│   ├── API_CONTRACTS.md
│   ├── DATA_FORMAT.md
│   ├── LAYER_PRECEDENCE.md
│   ├── MIGRATION_POLICY.md
│   ├── PLATFORM_SUPPORT.md
│   ├── PERSISTENCE_AND_RECOVERY.md
│   ├── INTEGRATION_GUIDE.md
│   ├── PERFORMANCE_BUDGETS.md
│   └── Examples/
└── Tests/
    ├── Unit/
    ├── Schema/
    ├── Serialization/
    ├── Transactions/
    ├── Layers/
    ├── Profiles/
    ├── Migration/
    ├── Persistence/
    ├── Recovery/
    ├── Security/
    ├── Platform/
    ├── Integration/
    ├── Concurrency/
    ├── FailureInjection/
    ├── Fuzz/
    ├── Stress/
    └── Compatibility/
```

Do not create empty files merely to make this tree appear complete. Add a file when its contract and owner are defined and there is a concrete implementation or test purpose. If a proposed area is not yet implemented, track it in the roadmap below.

---

## 15. Prioritized implementation roadmap

### P0 — Correctness blockers

- [ ] Fix the CMake test source path mismatch and establish a real test target.
- [ ] Separate and inventory the new API and legacy `GPlatform::Core` implementation.
- [ ] Make every accepted value serializable and deserializable, or reject unsupported types before commit.
- [ ] Strictly reject duplicate keys, invalid escapes, malformed numbers, and non-finite doubles.
- [ ] Add bounded input parsing and explicit error locations.
- [ ] Add transaction base-revision conflict detection.
- [ ] Define and test the exact semantics of defaults, required values, deletion, and null.
- [ ] Add tests for service, schema, serializer, deserializer, and store round trips.

**Exit gate:** no accepted in-memory value can be persisted into a file that the same version cannot read; invalid input cannot silently change effective state; concurrent stale writes cannot silently overwrite newer revisions.

### P1 — Reliable configuration lifecycle

- [ ] Integrate resolver and named layers into ConfigurationService.
- [ ] Add per-key provenance and deterministic precedence.
- [ ] Persist format and schema versions.
- [ ] Integrate migrations into load/save lifecycle.
- [ ] Implement transactional profile activation and legacy profile import.
- [ ] Replace fixed temporary-file writes with robust platform-correct atomic persistence.
- [ ] Add backup generations, integrity verification, and schema-aware recovery.
- [ ] Implement platform configuration/state/cache path providers.
- [ ] Add RAII watcher subscriptions and revisioned change events.

**Exit gate:** a user can load, resolve, validate, edit, migrate, save, restart, and recover configuration without losing a previously valid generation.

### P2 — Security and platform completeness

- [ ] Integrate Windows secret lifecycle end-to-end with explicit DPAPI scope.
- [ ] Implement macOS Keychain adapter.
- [ ] Implement Linux Secret Service adapter with documented provider availability behavior.
- [ ] Implement Android Keystore bridge and lifecycle.
- [ ] Introduce secret references and ensure ordinary serializer never receives plaintext secret material.
- [ ] Add access-control, redaction, rotation, and failure-injection tests.
- [ ] Add platform-specific integration tests and capability reports.

**Exit gate:** every supported platform reports real provider capability; unsupported operations fail closed; secret material never leaks into normal configuration persistence or diagnostics.

### P3 — Enterprise-grade schema, operations, and integration

- [ ] Add complete schema registry and cross-field constraint model.
- [ ] Add profile inheritance, import/export, diff, preview, and rollback.
- [ ] Add source providers for environment and command-line overrides.
- [ ] Add explain/provenance and safe configuration diff tools.
- [ ] Add migration preview and compatibility reports.
- [ ] Integrate selected Level 1 consumers through explicit adapters.
- [ ] Integrate higher-level consumers one by one with ownership and schema contracts.
- [ ] Add performance benchmarks, fuzzing, long-running stress tests, and compatibility suites.
- [ ] Define public API stability and semantic versioning policy.

**Exit gate:** all declared capabilities have automated contract coverage, supported-platform evidence, documentation, and at least one real consumer integration where applicable.

### P4 — Optional advanced capabilities

Only after P0–P3 are stable:
- [ ] Signed remote configuration provider.
- [ ] Policy bundles and administrator-enforced settings.
- [ ] Multi-project configuration catalogues.
- [ ] Configuration snapshots and rollback history.
- [ ] Live schema introspection for editor tooling.
- [ ] Encrypted/signed portable export where the threat model requires it.
- [ ] Observability export adapters with strict redaction.

These are optional extensions, not prerequisites for a reliable local engine configuration service.

---

## 16. Required test strategy

Tests must be attached to the owning module and runnable through its standalone CMake options. Tests must not depend on a GitHub Actions workflow being run.

### Unit tests

- Value type equality, copy/move, nested structures, numeric boundaries.
- Path parsing, invalid characters, empty segments, and key normalization.
- Schema registration, duplicate rules, defaults, constraints, deprecation.
- Validation errors and structured issue locations.
- Resolver precedence, tombstones, merge rules, and provenance.
- Transaction commit, rollback, conflict, and revision increments.
- Watcher subscription, unsubscription, callback failure, and lifetime.

### Serialization tests

- Round trip for every supported value type.
- Unicode, escapes, empty strings, line breaks, and large values.
- Duplicate keys, malformed numbers, invalid UTF-8, invalid escapes.
- Deterministic output and numeric precision.
- Unknown fields and unsupported format versions.
- Maximum file size, depth, entry count, and string length.

### Persistence and recovery tests

- First save, replacement save, interrupted write, stale temporary file.
- Concurrent process/writer contention.
- Permission denied, disk full, missing directory, rename/replace failure.
- Corrupt primary with valid backup.
- Corrupt backup with valid primary.
- Both generations invalid.
- Recovery report accuracy and no destructive repair before validation.

### Migration and profile tests

- Every supported old-to-new version path.
- Missing migration step.
- Migration failure leaves original data unchanged.
- Idempotency or explicit non-idempotency contract.
- Profile identity mismatch.
- Invalid profile rejected without changing active state.
- Profile switch rollback on consumer prepare failure.
- Legacy `.cfg` import preserves all supported values.

### Security and platform tests

- Unsupported platform adapter fails closed.
- No secret appears in logs, diagnostics, export, diff, or persisted normal settings.
- Invalid ciphertext rejected.
- Key rotation and access-denied behavior.
- Actual platform secure-store integration tests on each supported OS.

### Fuzz, stress, and performance tests

- Parser and schema fuzzing.
- Random nested configuration generation.
- Concurrent snapshot readers and transaction writers.
- Repeated subscribe/unsubscribe and hot reload.
- Large configuration load/resolve/save.
- Recovery under injected I/O failures.
- Benchmarks for startup parse, validation, resolution, commit, and persistence.

---

## 17. Integration contract for higher levels

Every consumer must:

1. Declare its settings schema in its owning system module or a schema contribution directory governed by this module's registry.
2. Use stable namespaced keys, for example `rendering.quality.shadow_resolution`.
3. Declare type, default, constraints, units, mutability, sensitivity, and documentation.
4. Read from a validated immutable snapshot, not by parsing a file directly.
5. React to revisioned change events only for settings it owns or consumes.
6. Prepare and validate resource changes before applying hot reload.
7. Avoid writing another authoritative copy of a key already owned by Configuration.
8. Never log or export secret material.
9. Provide compatibility and migration notes when renaming/removing keys.
10. Keep its own implementation under its owning `Levels/Level_N_.../` module; the Configuration module owns shared infrastructure, not every consumer's settings schema implementation.

### Example key ownership

| Key namespace | Likely owner | Notes |
|---|---|---|
| `runtime.*` | Runtime | Startup and lifecycle policy |
| `jobs.*` | Job System | Worker and scheduling preferences |
| `memory.*` | Memory Resources | Budgets and allocator policy |
| `events.*` | Event Bus | Queue and delivery limits |
| `rendering.*` | Rendering | Quality and backend preferences |
| `audio.*` | Audio | Device and mix preferences |
| `video.*` | Video systems | Encoding/export preferences |
| `editor.*` | Editor | User/workspace preferences |
| `project.*` | Project system | Project-scoped settings |
| `diagnostics.*` | Diagnostics | Safe logging and trace policy |

The namespace table is a proposed ownership convention. Each key must be registered by its actual owning subsystem before it is treated as an implemented setting.

---

## 18. Build, packaging, and repository integration

- Keep the module independently buildable as a Level 1 library.
- Export one stable public target: `GPlatform::Configuration`.
- Keep platform libraries private unless public headers genuinely require them.
- Define compiler warnings and platform feature checks consistently.
- Provide install/export package tests from a separate consumer project.
- Ensure all public headers compile in isolation and in the umbrella header.
- Avoid linking unrelated higher-level modules into Configuration.
- Add the module to the repository's Level 1 composition only through the approved Level 1 build integration contract.
- Do not change repository-root build files merely to make the documentation claim integration. Integration must be implemented and verified explicitly.
- Keep the test option off by default if required by the repository's standalone-module conventions, but ensure enabling it is correct and complete.

---

## 19. Operational and quality requirements

A production-ready release must document and measure:

- Startup load latency and memory overhead.
- Maximum supported configuration size and nesting depth.
- Maximum key count and value sizes.
- Snapshot acquisition and resolution cost.
- Transaction commit latency under contention.
- Persistence durability guarantees by platform.
- Recovery point and backup retention policy.
- Hot reload behavior and restart-required settings.
- Secret-provider availability and failure modes.
- API/format compatibility and migration guarantees.

Performance targets must be measured on supported hardware and recorded with methodology. Do not invent benchmark numbers or call an unmeasured target achieved.

---

## 20. Release acceptance checklist

A Configuration release is not production-ready until all applicable conditions are met:

- [ ] One authoritative module and public API under this directory.
- [ ] No unresolved competing legacy implementation ownership.
- [ ] CMake library and tests configure and build successfully on declared platforms.
- [ ] All accepted value types round-trip without data loss.
- [ ] Strict parser and resource limits are tested.
- [ ] Schema and cross-field validation are complete for declared capabilities.
- [ ] Effective layer precedence and provenance are deterministic.
- [ ] Transactions are revision-aware and conflict-safe.
- [ ] Persistence durability and recovery are tested with injected failures.
- [ ] Migrations preserve valid user data.
- [ ] Profiles activate transactionally and match the canonical format.
- [ ] Watcher lifetime and callback behavior are documented and tested.
- [ ] Secret storage is real on every platform declared as supported.
- [ ] Platform paths follow each platform's conventions.
- [ ] Higher-level integrations use the public API and are individually verified.
- [ ] Security review, fuzz tests, stress tests, and performance measurements are recorded.
- [ ] README, architecture, file map, API contracts, changelog, and platform support matrix match the actual implementation.

A checkbox may be marked complete only with evidence such as a source implementation, test, build result, platform integration result, or reviewed contract. Documentation alone does not prove implementation.

---

## 21. External standards and design references

Use these as design references and record the exact versions adopted by implementation:

- JSON Schema Draft 2020-12: https://json-schema.org/draft/2020-12
- JSON Schema validation vocabulary: https://json-schema.org/draft/2020-12/json-schema-validation
- XDG Base Directory Specification: https://specifications.freedesktop.org/basedir/
- OWASP Secrets Management Cheat Sheet: https://cheatsheetseries.owasp.org/cheatsheets/Secrets_Management_Cheat_Sheet.html

These references guide format validation, platform path conventions, and secret lifecycle practices. They do not imply that the current code already implements those standards.

---

## 22. Audit limitations and truthful status

This document records a static review of the repository tree and selected source files. No build, test executable, fuzz run, benchmark, runtime session, Android device test, macOS test, or Linux secret-store test was executed as part of this documentation change.

Therefore:
- A source file's presence is not proof that its feature is integrated.
- A public interface is not proof of a working platform adapter.
- A test source file is not proof that CMake builds or executes it.
- A schema document is not proof that the runtime validates against it.
- A standalone CMake target is not proof that higher-level GPlatform systems consume it.
- A roadmap item is planned until implemented and verified.

The next engineering work should begin with P0 correctness blockers, then proceed in the order P1, P2, P3. Do not skip correctness and durability in pursuit of additional feature count.

---

## 23. Change governance

- This module remains owned by Level 1 Foundation.
- New Configuration implementation and documentation belong under this module.
- Public API changes require compatibility review and consumer impact analysis.
- On-disk format changes require version increments and migration tests.
- Schema changes require owner, default, validation, mutability, and deprecation metadata.
- Security changes require threat-model review and platform evidence.
- Do not claim a feature is implemented unless its code path is integrated and called by the real service.
- Do not claim tests, builds, platform validation, or runtime behavior unless they were actually executed and observed.
- Any future implementation must preserve the repository's mandatory workflow: changes only on `main`; do not create or switch branches; never run or trigger GitHub Actions/workflows after a push. Workflow execution remains a manual action for the repository owner.

**End of official Configuration System master plan.**
