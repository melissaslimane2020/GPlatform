# LegacyConfigurationProfiles.cpp — Architectural Contract and Target-State Specification

> **Classification:** Historical implementation archive  
> **Owning system:** Level 1 — Foundation / Configuration  
> **Historical namespace:** `GPlatform::Core`  
> **Modern public contract:** `GPlatform::Configuration`  
> **Document intent:** Defines the responsibilities, invariants, security properties, migration semantics, and verification standard that a profile-management capability must satisfy. It is a target-state specification, not a claim that this archived translation unit currently provides those guarantees.

---

## 1. Executive purpose

Profile management gives an application a controlled, reproducible way to select a named configuration intent without creating a second configuration engine. A profile is a governed, versioned collection of configuration overrides and metadata. It is not an independent settings database, a bag of hard-coded defaults, an environment detector, or a bypass around schema validation, authorization, persistence, and audit.

The desired end state is one coherent profile lifecycle built on the modern Configuration model:

1. Identify a profile by a stable, validated identity.
2. Resolve its declared scope and ownership.
3. Load its immutable source representation.
4. Validate metadata, schema compatibility, parent relationships, and values.
5. Preview the effective changes against a known configuration revision.
6. Commit through the Configuration service's transaction and persistence boundaries.
7. Publish a new immutable snapshot only after the commit succeeds.
8. Record an auditable outcome without disclosing secret values.

This archived source remains useful as historical evidence for the former `GPlatform::Core` facade and its migration behavior. It must not become a second active implementation.

## 2. Architectural ownership and boundaries

### 2.1 Single source of truth

The modern `GPlatform::Configuration` module owns configuration values, schemas, validation, resolution, snapshots, persistence, recovery, secrets, authorization, and audit integration. Profile management must orchestrate these capabilities rather than reimplement them.

The intended modern ownership map is:

| Concern | Authoritative owner |
|---|---|
| Profile metadata, identity, scope, parent references and stored profile values | `ConfigurationProfileStore` |
| Typed values and immutable configuration snapshots | `ConfigurationValue`, `ConfigurationSnapshot` |
| Setting definitions, types, constraints and ownership rules | `ConfigurationSchema` / schema registry |
| Effective-value precedence and provenance | `ConfigurationResolver` |
| Validation and diagnostics | `ConfigurationValidator` and schema contracts |
| Preview, apply, cancellation and transactional publication | `ConfigurationService` / apply and transaction facilities |
| Durable file format, integrity, authentication and atomic replacement | `FileConfigurationStore` |
| Secret protection and secure memory handling | `ConfigurationSecretProtector`, `ConfigurationSecretValue` |
| Authorization, audit and recovery | Their corresponding modern Configuration services |

The archived `ConfigurationProfileManager` and `ConfigurationMigrationManager` names describe historical APIs only. New consumers must not include legacy `GPlatform/Core` headers or link this source to obtain profile behavior.

### 2.2 Profile is not a resolver layer

A profile is a reusable, named configuration artifact. A resolver layer is a runtime source participating in precedence evaluation. These concepts must remain distinct.

The accepted profile scopes are **Global, Project, User, and Organization**. Session, Task, Runtime, Device, Workspace, Tenant, and Policy may be resolver contexts or sources where supported, but must not silently become profile scopes. Any expansion of the profile-scope model requires an explicit architecture decision, schema evolution, and isolation tests.

Distributed storage, cloud synchronization, cross-device replication, and conflict resolution are provider/host responsibilities. Metadata such as organization or tenant identifiers does not itself implement multi-tenancy or synchronization.

### 2.3 Archive boundary

This file is retained under `src/Legacy/Archive/`. It is not part of the modern library's source list. Do not add it to `GPlatformConfiguration`, restore removed compatibility headers, or create a parallel legacy runtime to make archived tests compile.

Compatibility is primarily a **data compatibility** promise: supported historical file representations may be read and migrated by the modern deserializer/import pipeline. It is not a promise that old C++ classes, ABI, or ownership semantics remain supported.

## 3. Profile identity and metadata contract

Every profile must have a stable identity independent of its display name or filename. Identity must be unique within its declared scope and namespace. Names must be non-empty, normalized according to a documented Unicode and case policy, bounded in length, and safe for storage and diagnostics.

A profile record should carry, at minimum:

- Stable profile identifier and display name.
- Profile format version.
- Schema-contract version.
- Minimum reader version.
- Scope and scope identifier.
- Source/provenance and owning principal or organization where applicable.
- Human-readable description and optional tags.
- Explicit parent profile references.
- Typed override values.
- Creation/update metadata and a revision or content digest where supported.

The reader must reject missing required fields, unknown mandatory fields, invalid enum values, malformed identifiers, inconsistent scope identifiers, duplicate identities, unsupported versions, and records whose declared minimum reader exceeds the current reader.

Display names must never be used as authorization credentials or as the sole storage key. File paths must be derived from validated opaque identifiers or safe repository keys, not directly from untrusted display strings.

## 4. Profile semantics and value ownership

A profile contains **explicit overrides only**. Schema defaults remain owned by the schema and must not be copied into every profile merely to make a profile appear complete. This prevents defaults from drifting and makes profile diffs meaningful.

Each override must resolve to a known schema definition and satisfy:

- Exact declared value type; no silent coercion.
- Range, enumeration, pattern, and domain constraints.
- Setting ownership and mutability policy.
- Scope and environment applicability.
- Deprecation and replacement rules.
- Secret classification and storage requirements.
- Any cross-setting invariants declared by the schema.

Unknown keys must not be silently discarded. They must be rejected or preserved only through an explicitly versioned extension namespace with a defined owner and compatibility policy. A plugin's extension keys must not be allowed to impersonate core-owned settings.

A profile switch must not erase unrelated project, user, plugin, or runtime state. The profile contributes only its declared overrides to the intended scope. Effective values are calculated by the resolver under the documented precedence and enforcement policy.

## 5. Parent profiles and composition

If profile inheritance is supported, parent references must be explicit, scope-compatible, and resolvable. The implementation must detect cycles, missing parents, duplicate ancestors, invalid cross-organization references, and excessive inheritance depth.

Composition must be deterministic. The contract must specify whether a child replaces or merges each supported value structure; ambiguous deep-merge behavior is prohibited. For scalar settings, a child override replaces the inherited value. For structured values, merge semantics must be schema-defined rather than guessed by generic map merging.

The resolved profile should retain provenance for each effective value: the profile or source that supplied it, the inheritance path, and the reason an override won or was rejected. Secret values must never appear in provenance output.

A profile graph must be validated as a whole before activation. Partial inheritance must never be published.

## 6. Loading, preview, and atomic activation

Profile activation is a transaction, not a sequence of in-place writes.

The required lifecycle is:

1. Capture the current immutable configuration snapshot and its revision.
2. Read the selected profile and all required parent records from a consistent store view.
3. Validate identity, scope, ownership, version compatibility, and integrity.
4. Resolve inheritance and explicit overrides deterministically.
5. Validate the complete candidate against the current schema and runtime context.
6. Produce a preview containing safe before/after summaries, source provenance, warnings, and conflicts.
7. Bind the preview to the source profile revision, schema revision, context revision, and base configuration revision.
8. Re-check authorization and revision preconditions at commit time.
9. Apply through the Configuration service's transaction/apply path.
10. Persist atomically and publish the new snapshot only after durable commit succeeds.
11. Emit audit and diagnostics for the outcome.

If any stage fails, the currently published configuration remains unchanged. No partially applied keys, half-switched profile identity, or stale preview may leak into live state.

A preview is single-use or otherwise protected against replay. If the base configuration, profile, schema, policy, or relevant context changes after preview, commit must fail with a structured stale-preview/conflict result and require a new preview.

Callbacks, observers, and external consumers must not execute while internal store or service locks are held. Notifications occur after commit and publication, with a stable revision and well-defined ordering.

## 7. Profile switching and runtime behavior

Selecting a profile must not implicitly change the process environment, build configuration, command-line arguments, or host identity. The host supplies the `ConfigurationContext`; profile name is not an environment selector.

The profile system must distinguish:

- **Selected profile:** the requested reusable artifact.
- **Applied profile:** the profile whose transaction successfully committed.
- **Effective configuration:** the resolved values after all applicable sources and policies.
- **Runtime-consumed configuration:** the snapshot revision actually adopted by a component.

A successful storage commit does not prove that every runtime subsystem has applied the new values. Components with deferred or restart-required settings must report their application state explicitly. The service must expose failures and pending application status rather than claiming global success.

Switching between profiles must remove only overrides owned by the previous profile contribution at the relevant scope. It must preserve unrelated values and correctly reveal lower-precedence sources when an override is removed.

## 8. Migration and legacy import contract

Historical `key=value` files and older profile representations are import inputs, not authoritative modern profile storage.

Migration must be explicit, versioned, deterministic, and repeatable:

- Parse into a detached candidate; never mutate the original while parsing.
- Enforce file-size, line-length, key-length, value-length, and record-count limits.
- Reject malformed syntax, invalid encodings, duplicate keys where the format disallows them, and ambiguous version markers.
- Use a registered migration step for every version edge; never skip an unknown version.
- Preserve unknown user/plugin data only under a documented compatibility rule.
- Resolve renamed-key collisions deterministically and report both source and destination.
- Validate the complete migrated candidate against the target schema.
- Reject files created by a newer unsupported version.
- Generate a durable, access-restricted pre-migration backup before replacement.
- Commit through the modern atomic persistence service.
- Retain a structured report: source/target versions, applied steps, changed keys, warnings, backup identity, and failure reason.

Migration must be idempotent. Re-running it on an already-current artifact must not create another backup or rewrite the file without a reason. If backup creation, validation, integrity verification, or atomic replacement fails, the original remains recoverable and the failure is explicit.

Do not expose raw secret values in migration reports, logs, exception text, diffs, or backup diagnostics. Sensitive values must be transformed using the modern secret-protection contract; a legacy prefix or historical checksum must not be treated as proof of modern authentication.

## 9. Security, privacy, and authorization

Profile files may contain operationally sensitive values. Security must be enforced at every boundary, not only when saving.

The required controls are:

- Authenticate the caller using a trusted host-issued principal.
- Authorize read, preview, create, update, import, export, activate, delete, and restore as separate actions where policy requires.
- Enforce scope isolation for Global, Project, User, and Organization records.
- Prevent caller-supplied claims from being treated as trusted roles or tenant identity.
- Protect secret values at rest with the platform secret protector and authenticated storage where configured.
- Use cryptographically secure randomness for generated keys/nonces.
- Restrict profile and backup file permissions to the intended owner/context.
- Verify integrity/authentication before decoding or applying stored data.
- Redact secrets from logs, diagnostics, audit payloads, previews, exceptions, and change summaries.
- Minimize secret lifetime in memory and securely erase temporary secret buffers where feasible.
- Apply resource limits before parsing untrusted profile files.
- Reject path traversal, symlink/reparse-point escapes, unsafe filenames, and cross-scope substitution.
- Record security-relevant actions and failures without recording secret material.

A profile's `owner`, `source`, `scope_id`, or descriptive metadata is data, not proof of authorization. The trusted service context must decide access.

## 10. Persistence, consistency, and recovery

Modern profile persistence must use the Configuration storage abstraction. It must not open profile files independently through ad-hoc streams in active runtime code.

The store must define:

- Atomic record replacement and crash-consistent commit semantics.
- Unique temporary names safe across threads and processes.
- Cross-process coordination or an explicit single-writer contract.
- Durable flush and directory metadata handling appropriate to the platform.
- Integrity/authentication verification and format-version handling.
- Bounded reads and writes.
- Backup and retention policy.
- Recovery behavior for interrupted writes and corrupt records.
- Revision/conflict semantics for concurrent writers.

A successful write must mean the documented durability boundary was reached. If the platform cannot provide a requested guarantee, the result must state the weaker guarantee rather than overstate durability.

## 11. Diagnostics, audit, and observability

Every profile operation should return structured results with stable error codes, safe context, and actionable remediation. Diagnostics should distinguish invalid identity, inaccessible scope, unsupported version, schema failure, missing parent, inheritance cycle, stale preview, authorization denial, integrity failure, persistence failure, and runtime-application failure.

Audit events should identify the actor, operation, profile identity and scope, correlation ID, base and resulting revisions, outcome, and changed-key names where policy permits. Secret values and secret-derived hashes must not be exposed as ordinary audit fields.

Operational telemetry may include duration, record size, migration count, validation outcome, and conflict rate. It must not turn configuration values into telemetry labels.

## 12. Required verification strategy

The archived profile tests are historical evidence only. New behavior must be tested against the modern `GPlatform::Configuration` API and linked to the modern target.

The target test suite should include:

### Unit and contract tests
- Identity normalization, uniqueness, invalid names, and safe storage keys.
- Metadata completeness, unknown fields, enum validation, and version compatibility.
- Scope and ownership validation.
- Typed override validation and schema evolution.
- Parent composition, precedence, cycle detection, missing parents, and deterministic provenance.
- Default ownership: defaults come from schema, not duplicated profile values.
- Unknown extension-key policy and collision behavior.

### Integration tests
- Create, read, update, list, preview, commit, switch, export/import, and delete lifecycle.
- Preservation of unrelated settings during activation and switching.
- Integration with resolver, schema registry, service, transaction, store, audit, and authorization.
- Runtime application outcomes, including restart-required settings.
- Installed-package consumer coverage where public profile APIs are exported.

### Failure-recovery tests
- Invalid or truncated profile records.
- Missing/corrupt parent records.
- Backup creation failure and atomic replacement failure.
- Crash/restart around each persistence boundary.
- Stale preview and concurrent profile/configuration revision changes.
- Interrupted migration and repeat migration.
- Corrupt or unauthenticated storage and recovery from a valid backup.

### Security tests
- Cross-user/project/organization isolation.
- Forged owner/scope metadata.
- Unauthorized preview, activation, export, and deletion.
- Path traversal and symlink/reparse-point attacks.
- Secret redaction in every diagnostic and audit path.
- Tampered records, replayed previews, and invalid authentication tags.
- Resource-exhaustion inputs and parser limits.

### Concurrency and stress tests
- Concurrent readers during profile updates.
- Multiple writers attempting the same profile revision.
- Simultaneous preview and activation against changing configuration revisions.
- Large profile sets, deep inheritance limits, and bounded memory use.
- Deterministic resolution under repeatable concurrent workloads.

Tests must assert observable behavior and state invariants. A test source file existing is not proof that it is built, executed, or passing. Build and runtime claims must be tied to actual results from supported Windows and Android environments.

## 13. Platform and build integration

The active Configuration module currently declares Windows desktop and Android as its supported Phase 1 targets. Profile behavior must follow those platform boundaries and use their supported storage and secret-protection backends.

Do not infer Linux or macOS support from portable-looking C++ code or partial POSIX branches. A new platform requires a complete backend, security review, package integration, and platform-specific tests.

The archived translation unit includes Windows-specific APIs and old `GPlatform/Core` headers. This is another reason it must remain outside the modern cross-platform target. Its presence in the archive must not affect modern package exports, installed headers, target dependencies, or consumer builds.

## 14. Relationship to adjacent Configuration components

- **ConfigurationProfileStore:** authoritative profile repository and profile-record lifecycle.
- **ConfigurationResolver:** computes effective values and explains precedence; it does not own profile identity.
- **ConfigurationSchema / ConfigurationValidator:** define and enforce legal settings and profile compatibility.
- **ConfigurationService:** coordinates preview, authorization, transaction, persistence, snapshot publication, and application.
- **ConfigurationMigration / deserializer:** convert supported historical representations into current records.
- **ConfigurationSnapshot:** immutable view with revision and profile metadata as appropriate.
- **FileConfigurationStore:** durable, authenticated, integrity-checked storage.
- **ConfigurationBackupRepository / Recovery:** restore points and recovery workflow.
- **ConfigurationAudit / Diagnostics:** safe traceability of profile lifecycle operations.

No component may bypass these boundaries by directly mutating another component's internal state or by writing the underlying files itself.

## 15. Acceptance criteria

The desired profile capability is acceptable only when all of the following are true:

1. There is one modern public API and one authoritative profile store.
2. Profile identity, scope, ownership, format version, and schema version are explicit and validated.
3. Defaults remain schema-owned; profiles store intentional overrides.
4. Inheritance and precedence are deterministic and explainable.
5. Activation uses preview plus revision-bound transactional commit.
6. Failure leaves the previously published configuration unchanged.
7. Migration is versioned, idempotent, backed up, validated, and atomic.
8. Secrets are protected and redacted across storage, diagnostics, audit, and preview.
9. Authorization and isolation are enforced by trusted service context.
10. Persistence and recovery guarantees are documented and tested.
11. Windows and Android integration is verified; unsupported platforms are not advertised.
12. Active tests exercise the modern API; archived tests remain clearly classified as historical.
13. No duplicate legacy profile engine or direct-file shortcut exists in the runtime.

## 16. Explicit non-goals

This component must not become:

- A replacement for the Configuration resolver or schema registry.
- A mechanism for silently selecting build modes or runtime environments.
- A distributed profile synchronization service.
- A secrets vault independent of the platform secret-protection contract.
- A UI implementation or direct dependency on Editor/Player presentation layers.
- A generic arbitrary-code plugin loader.
- A second persistence engine beside Configuration stores.
- A compatibility promise for the old `GPlatform::Core` ABI.

---

## 17. Repository status and evidence discipline

This document specifies the intended architecture and acceptance contract. It does **not** certify that the archived implementation satisfies it, that all listed capabilities are implemented, or that any build/test suite has passed.

Repository-level compatibility decisions classify `src/Legacy/Archive/LegacyConfigurationProfiles.cpp` and `Tests/Legacy/Archive/LegacyConfigurationProfilesTests.cpp` as historical, non-active sources. The active replacement is the modern `GPlatform::Configuration` profile/store/service architecture. The legacy test archive maps profile coverage to modern service and schema-contract tests; new profile behavior must be tested there.

Any future implementation change must update the modern API, active source ownership, tests, package/build integration, compatibility documentation, and this contract together. Do not reactivate this archived file merely to satisfy a historical test target.
