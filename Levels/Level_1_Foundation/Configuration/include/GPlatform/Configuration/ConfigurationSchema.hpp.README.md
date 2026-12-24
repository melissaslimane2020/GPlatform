# ConfigurationSchema.hpp — Canonical Schema Contract and Engineering Specification

> **Document type:** normative design specification for the public C++ schema contract  
> **Owning level:** Level 1 — Foundation  
> **Public header:** `include/GPlatform/Configuration/ConfigurationSchema.hpp`  
> **Implementation owner:** `src/Schema/ConfigurationSchema.cpp`  
> **Primary collaborators:** `ConfigurationPath`, `ConfigurationValue`, `ConfigurationContext`, `ConfigurationValidator`, `ConfigurationService`, serialization, profile, persistence, migration and diagnostics components.

This document defines what `ConfigurationSchema.hpp` is required to be as a production-grade public contract. It is a target-state specification, not a claim that every described capability is already implemented or tested. Where the current repository has a partial implementation, the normative requirements below take precedence over accidental current behavior, subject to an explicit compatibility and migration plan.

---

## 1. Mission and architectural position

`ConfigurationSchema.hpp` defines the declarative contract for configuration data. It describes which configuration paths exist, which values are valid, when a rule applies, how settings relate to one another, what metadata consumers need, and which schema versions can read or migrate a persisted configuration.

It is a **definition and metadata layer**, not the component that:

- owns the live configuration values;
- loads or saves files;
- performs encryption, secret protection, authentication or authorization;
- applies settings to runtime systems;
- watches files or emits change notifications;
- executes migrations;
- resolves configuration-layer precedence;
- renders an editor UI; or
- silently repairs invalid persisted state.

Those responsibilities remain with their owning services. The schema supplies a single, reviewable source of truth that those components consume through explicit contracts.

### 1.1 Foundation-level ownership

The module lives in `Levels/Level_1_Foundation/Configuration`. Higher levels may register and consume schema rules, but must not create a competing schema engine or bypass the Foundation validator. The schema must remain independent of rendering, editor widgets, game runtime, audio, project UI and platform-specific UI frameworks.

### 1.2 Core design principles

1. **Declarative, deterministic and inspectable:** the same schema and validation context produce the same validation result.
2. **Strict by construction:** malformed definitions are rejected when registered, not deferred until a user value happens to exercise them.
3. **Context-aware:** application, environment, platform, feature and scope applicability are explicit.
4. **Versioned:** persisted configuration format version and schema contract version are distinct, documented concepts.
5. **Safe for secrets:** sensitivity metadata informs handling and disclosure, but never substitutes for secret storage or access-control enforcement.
6. **Composable:** nested structures and cross-setting constraints have bounded complexity and deterministic behavior.
7. **Portable:** public declarations do not expose platform-specific implementation types.
8. **Backward-conscious:** compatibility behavior is explicit, tested and removable only through a documented migration.
9. **Auditable:** production exceptions, deprecations and schema changes have identifiable ownership and review rationale.
10. **No false guarantees:** metadata such as `RestartRequired` describes required behavior; it does not itself restart a process or apply a setting.

---

## 2. Public API boundary

The header should expose only stable data types, enums and the `ConfigurationSchema` declaration needed by clients to define and inspect contracts.

### 2.1 Header hygiene

- Use `#pragma once` or the repository's consistent include-guard convention.
- Include every standard or project header required by the public declarations directly; do not rely on transitive includes.
- Avoid implementation-only dependencies such as filesystem, operating-system APIs, JSON libraries, cryptographic libraries, thread primitives or UI frameworks.
- Use fixed-width integer types for persisted/version identifiers where their width is part of the contract.
- Use `std::size_t` only for in-memory sizes and collection limits.
- Keep non-template implementation out of the public header and in `src/Schema/ConfigurationSchema.cpp`.
- Keep public names inside `GPlatform::Configuration`.
- Document ownership, lifetime, units, defaults, error behavior and compatibility for every public field and operation.
- Maintain a deliberate include order and formatting consistent with adjacent Configuration headers.

### 2.2 Value and path dependencies

A rule path must be a valid, canonical `ConfigurationPath`. Values and defaults use `ConfigurationValue`, not untyped stringly-typed payloads. The schema must not reinterpret arbitrary strings as numbers, booleans, paths or secrets.

The schema's public contract must remain compatible with the value model's supported alternatives: null, boolean, signed integer, finite floating-point number, UTF-8 string, array and object. If the value model evolves, schema type matching, serialization, validation, equality, JSON export and migration tests must evolve together.

### 2.3 ABI and source compatibility

Public struct layout changes can affect ABI. Changes to enum values, public fields, default semantics, method signatures or serialized identifiers require compatibility review. Do not reorder or renumber persisted enum representations without an explicit versioned migration. Prefer additive, documented evolution and keep implementation details private.

---

## 3. Type system and rule model

### 3.1 Supported type vocabulary

The schema should define one canonical type vocabulary and a deliberate alias policy. The conceptual types are:

| Canonical type | Accepted value representation |
|---|---|
| `null` | null/monostate |
| `boolean` | boolean |
| `integer` | signed 64-bit integer |
| `number` | finite integer or floating-point number |
| `string` | valid UTF-8 string |
| `array` | ordered array of configuration values |
| `object` | string-keyed object of configuration values |

Legacy aliases such as `bool`, `int`, `int64`, `double` and `float` may be accepted at input boundaries only if they normalize to a canonical representation. Export should use canonical JSON Schema types. Alias acceptance must not create different runtime semantics.

An absent `expected_type` is not permission to accept arbitrary data in production. It is a deliberate unconstrained rule only where the owning contract explicitly allows it; production-contract validation should be able to reject such under-specified rules.

### 3.2 ConfigurationRule

A rule describes one canonical configuration path and its contract. The target rule model must cover the following dimensions.

#### Identity and typing

- `path`: non-empty canonical path; unique within a schema.
- `expected_type`: optional during schema construction, but required where the contract demands a strongly typed production setting.
- `default_value`: optional typed default. A default must satisfy the entire rule, nested schema and applicable constraints. A default is metadata; registering a rule must not silently write it into a live store.
- `required`: whether a value must exist when the rule applies in the active context. It must not mean “required in every platform, profile and environment”.

#### Scalar validation

- `minimum` and `maximum`: inclusive numeric bounds; finite values only; minimum must not exceed maximum.
- `allowed_values`: a non-empty, duplicate-free set when specified; every member must match the declared type. Equality must use the value model's well-defined semantics.
- `minimum_length` and `maximum_length`: string length limits measured in Unicode code points, not UTF-8 bytes. Invalid UTF-8 must fail validation when character-based rules are applied.
- `string_pattern`: a documented regular-expression dialect and full-string matching contract. Pattern compilation failures must be reported at rule-registration time.
- `format`: a named, documented format with real validation semantics. A substring heuristic is not sufficient for formats such as email or URI. Unsupported format identifiers must be rejected.
- Numeric constraints must reject NaN and positive/negative infinity. Integer bounds must not silently lose precision through conversion to `double`; comparisons should preserve the original numeric domain.

#### Applicability

- `applications`, `environments`, `platforms`, `features`: explicit allow-lists. An empty list means unrestricted for that dimension. A non-empty list applies only when the active context matches the documented rule.
- Matching must be deterministic and case policy must be explicit. Do not normalize identifiers inconsistently between schema registration, context construction and validation.
- A rule that does not apply to the active context must not cause a missing-required-value failure, default insertion, constraint side effect or accidental rejection of an unrelated setting.
- Feature conditions must have unambiguous semantics: each declared feature requirement must be satisfied. If future contracts need any-of/none-of logic, represent it explicitly rather than overloading the existing list.

#### Governance and runtime behavior metadata

- `sensitivity`: Public, Internal, Confidential or Sensitive.
- `scope`: Global, Project, User or Organization in the current public model. Any future Tenant, Workspace, Device, Session or Task scope requires explicit identity, precedence, isolation and authorization semantics; it must not be inferred from unrelated context strings.
- `mutability`: Mutable, Immutable or StartupOnly.
- `apply_policy`: Immediate, ReloadRequired or RestartRequired.
- `owner`: accountable subsystem/team identifier.
- `description`, `documentation`, `translation_key`, `category`, `unit`: user-facing and tooling metadata with documented meaning.
- `deprecated` and `replacement_path`: deprecation contract. A replacement must be valid, resolvable and type-compatible where possible; a deprecated rule without a replacement must state why it remains supported.
- `production_exception`: explicit, non-empty, reviewable rationale for a rule that cannot satisfy a production metadata requirement. It is not a general bypass for validation, security or ownership.

These fields are descriptive contract data. Authorization, mutability enforcement, secret protection and apply scheduling must be enforced by their respective services; consumers must not assume the schema alone enforces them.

### 3.3 Metadata completeness

A production schema should identify the functional owner, category and meaningful description/documentation for each rule. Empty or whitespace-only metadata is not valid. The exception path must be explicit and auditable. Production bootstrap must invoke the production-contract check before the schema is frozen and before configuration operations are admitted.

---

## 4. Nested object and array contracts

Nested rules define the shape of structured values below a top-level path.

### 4.1 Object rules

A nested object rule must support:

- expected object type;
- named child properties;
- per-property expected type and required status;
- explicit policy for unknown child properties;
- recursive child rules;
- bounded nesting depth.

Property names must be valid segments under the same path/name policy used by the rest of Configuration. Duplicate or ambiguous property names must be rejected. Required child properties are required only when their containing object exists and the nested rule applies.

### 4.2 Array rules

An array rule must support:

- an optional item schema;
- unique-item enforcement;
- minimum and maximum item count;
- deterministic index-aware error paths.

Array limits must be ordered and bounded. Uniqueness uses the documented `ConfigurationValue` equality semantics; it must not depend on hash iteration order or pointer identity.

### 4.3 Recursive safety

A schema definition must be finite and acyclic. If the public representation uses shared ownership for nested nodes, registration must detect cycles and reject them. The validator and exporter must enforce a conservative maximum depth and resource budget to prevent stack exhaustion or adversarially expensive schemas.

Every recursive validation failure must identify the exact path, including property names and array indices, without exposing secret values.

### 4.4 Full parity between root and nested constraints

Nested properties must eventually support the same meaningful scalar constraints as top-level rules: enum, numeric bounds, string length, pattern, format, defaults where meaningful, deprecation metadata where required, and child applicability only if its semantics are explicitly defined.

Do not silently accept nested metadata that the validator ignores or that the JSON Schema exporter drops. Unsupported nested features must be rejected at registration, not accepted as decorative fields.

---

## 5. Cross-setting constraints

A `ConfigurationConstraint` expresses a relationship between two registered rule paths.

The supported conceptual kinds are:

- **Requires:** when the trigger path equals the trigger value, the target path must exist.
- **Forbids:** under the same trigger condition, the target path must not exist.
- **Equals:** the target must exist and equal the declared target value.
- **NotEquals:** the target must exist and differ from the declared target value.

Registration requirements:

1. Both paths must be valid and refer to registered rules.
2. Trigger and target values must match their corresponding declared types.
3. `Equals` and `NotEquals` require a target comparison value; other kinds must reject irrelevant comparison values unless the contract explicitly defines them.
4. The constraint kind must be a recognized enumerator.
5. Duplicate constraints and contradictory constraints should be detected or reported by a dedicated schema consistency check.
6. Constraint applicability must be coherent with both referenced rules and the active context.
7. Error messages must be safe, stable enough for diagnostics, and must never interpolate secret values.

Validation order must be deterministic: validate applicable individual rules, then evaluate applicable cross-setting constraints in a stable order. The first-error API may return one error; if aggregate diagnostics are later required, add a separate API rather than changing existing semantics silently.

A constraint is not a dependency scheduler and must not execute callbacks or mutate configuration.

---

## 6. Schema versioning and migration descriptors

### 6.1 Two different version domains

Do not conflate:

- **Configuration format version:** the encoding/layout version stored with a snapshot and understood by serializers/stores.
- **Schema contract version:** the semantic version of the configuration contract: keys, types, defaults, constraints, applicability and metadata.

A file format can remain unchanged while a schema contract evolves, and vice versa. The schema version must be persisted with the configuration snapshot or an unambiguous envelope/header so that loading code can select the correct contract.

### 6.2 Contract version invariants

- Current contract version is positive.
- Minimum reader version is positive and cannot exceed current contract version.
- Versions cannot move backwards through ordinary mutation.
- A reader must fail closed with a structured compatibility error when it cannot safely interpret a newer required contract.
- A schema revision counter is an in-memory change token, not a substitute for a persisted contract version.
- Every semantic schema mutation must advance the schema revision exactly once; failed mutations must leave all state and revision unchanged.

### 6.3 Migration descriptors

A migration descriptor identifies a transition from one contract version to a later version, with a stable identifier and human-readable description.

The descriptor registry must guarantee:

- positive source and target versions;
- target greater than source;
- target not newer than the current schema contract;
- unique, stable migration identifiers;
- no ambiguous outgoing transition from a source version;
- no cycles;
- a deterministic, complete path from every supported old version to the current version (or an explicit unsupported-version result);
- no silent skipping of an intermediate required migration.

The descriptor does **not** itself perform the migration. Executable migration functions belong to the migration subsystem, which must register implementations against these identifiers and run them transactionally on a candidate snapshot. A migration must preserve data it does not own, report lossy transformations, validate the result against the target schema, and never publish a partially migrated snapshot.

### 6.4 Atomic mutation

Operations such as `AddRule`, `AddConstraint`, `AddMigration`, `SetContractVersion` and `SetRejectUnknownKeys` must have strong failure guarantees: validate all preconditions first, then commit the change atomically. On failure, rules, constraints, migrations, version fields and revision remain unchanged.

---

## 7. Unknown-key policy and strictness

The schema must expose an explicit open/closed-world policy.

- **Open schema:** unknown keys may be retained for compatibility, but they are not thereby declared valid, typed, safe or production-approved.
- **Closed schema:** every stored or incoming key must resolve to a registered applicable rule under the documented path model; unknown keys are rejected.

Changing from open to closed must be a validated atomic transition. If existing stored data contains unknown keys, the change must fail with actionable diagnostics or require an explicit migration/cleanup transaction. It must never flip the policy while leaving the service in a partially strict state.

The same policy must apply consistently to direct writes, batch commits, imports, profile activation, deserialization, recovery and single-value validation. A path not applicable to the current context must not be confused with an unknown path.

---

## 8. Validation contract and error behavior

`ConfigurationSchema` owns definition-time validation; `ConfigurationValidator` owns value-time validation.

### 8.1 Definition-time validation

Before a rule or relationship is admitted, reject:

- empty or malformed paths;
- duplicate paths;
- unknown type identifiers;
- defaults incompatible with declared types;
- defaults outside enum, range, string, format or nested constraints;
- non-finite or inverted numeric bounds;
- inverted length/item limits;
- invalid or unsupported regular expressions/formats;
- duplicate allowed values;
- invalid nested definitions, cycles or excessive depth;
- invalid scope/applicability metadata where constrained by the contract;
- malformed deprecation replacement paths;
- invalid constraint references or operands;
- invalid migration graphs and version metadata.

### 8.2 Runtime validation

For a value or complete object, enforce:

1. context applicability;
2. existence of required applicable values;
3. type;
4. nested object/array structure;
5. allowed values;
6. numeric constraints;
7. UTF-8 and string constraints;
8. cross-setting constraints;
9. unknown-key policy.

The precise ordering may be refined, but it must be deterministic and documented. No validator path may mutate the input object, insert defaults, normalize user data silently or write to persistence.

### 8.3 Structured errors

Use the existing `ConfigurationResult` / `ConfigurationError` model. Errors should carry a stable error category, canonical path, safe message and, where the shared error contract supports it, rule/constraint identifier and contextual metadata. Do not return success when a rule is skipped because of malformed context or an internal validator failure.

Validation errors must not include raw secret values, authentication material or sensitive payload fragments. Diagnostics should report the path and failed condition, not the secret itself.

---

## 9. JSON Schema export

`ToJsonSchema()` is a serialization of the schema contract, not a second validator and not a best-effort pretty-printer.

### 9.1 Required behavior

- Emit valid JSON using a documented JSON Schema draft (the module's current companion schema declares Draft 2020-12).
- Escape all strings and control characters correctly.
- Preserve integer and floating-point precision.
- Reject or report non-finite numeric values; never emit invalid JSON tokens.
- Emit canonical type names.
- Emit defaults, enum, numeric/string limits, patterns, nested properties, required child fields, array items, uniqueness and item counts where supported.
- Emit the root unknown-property policy accurately.
- Represent cross-setting constraints faithfully where JSON Schema can express them.
- Preserve GPlatform-specific metadata using namespaced extension keys.
- Include contract version, minimum reader version and migration descriptors.
- Produce deterministic output for equivalent schema definitions, independent of insertion order where the contract treats order as irrelevant.
- Have a defined error channel. Returning an empty string for an export failure is insufficient unless the API explicitly documents it and the caller can distinguish failure from an empty/invalid schema.

### 9.2 Semantic parity

The generated document must not claim stronger or weaker behavior than the runtime validator. Context-dependent applicability, scope, feature gates, deprecation, sensitivity and apply policy may need extension metadata or explicit schema variants. Consumers must not assume an ordinary JSON Schema validator enforces GPlatform authorization, secret handling or runtime apply semantics.

A top-level dotted configuration path must not be exported as a literal JSON property if the actual serialized document represents a nested object, unless the configuration file format explicitly uses flat dotted keys. The schema's serialization model must be defined once and shared by the exporter, deserializer and validator.

### 9.3 Round-trip and conformance

The exported JSON must parse with an independent Draft 2020-12 implementation. Tests must compare representative generated schemas against runtime validation results, including nested structures, conditional rules, unknown-key behavior, numeric precision and context-specific rules.

---

## 10. Sensitivity, secrets and security boundaries

Sensitivity is classification metadata, not encryption.

- Public/Internal/Confidential/Sensitive must have documented disclosure and handling expectations.
- Sensitive rules should be connected to the secret-value and secret-storage flow by the service layer.
- The schema must never contain plaintext credentials, tokens, private keys or other secret values in metadata, defaults, descriptions, error messages or exported diagnostics.
- Secret values must not be exposed through ordinary snapshots, logs, JSON Schema output, editor search results or validation errors.
- A sensitivity label must not grant access. Authorization is enforced by the Configuration policy and principal-aware service operations.
- A rule's scope is not a tenant-isolation boundary by itself.
- Schema export must be safe to publish only after filtering or classifying metadata according to the consuming trust boundary.
- Regular expressions and nested schemas are untrusted input if schemas can be loaded externally. Apply bounded compilation, depth and execution budgets; avoid catastrophic backtracking or use a safer regex engine/policy.

Schema definitions themselves may be sensitive operational metadata. Production export and diagnostics should have explicit authorization and redaction rules.

---

## 11. Lifecycle, immutability and concurrency

A schema is normally assembled during bootstrap, validated, frozen, then shared read-only with validators and services.

### 11.1 Preferred lifecycle

1. Construct an empty schema builder.
2. Register rules and constraints.
3. Register migration descriptors.
4. Set contract and minimum-reader versions.
5. Set unknown-key policy.
6. Run full schema consistency and production-contract validation.
7. Freeze/publish the schema as an immutable snapshot.
8. Let runtime consumers read that snapshot.
9. For a schema update, build and validate a new candidate, then atomically publish it; do not mutate a schema currently being read.

### 11.2 Thread-safety

The public contract must explicitly state whether mutation is single-threaded and whether read operations are safe concurrently. The preferred production contract is immutable-after-publication with lock-free or safely synchronized reads.

If mutable concurrent access is supported, all mutations and reads must be synchronized and returned references/pointers must have a documented lifetime. Returning a raw pointer into a vector while concurrent mutation can reallocate it is not safe.

The current `Find()`/container-reference style is suitable only when callers cannot mutate concurrently. Do not advertise thread safety until the implementation and tests prove it.

### 11.3 Revision semantics

Revision is monotonically increasing for successful semantic mutations, never for failed/no-op operations unless explicitly specified. It can be used by caches and snapshot consumers to detect stale validation results. It is not a durable version, a timestamp or a globally unique identifier.

---

## 12. Integration contracts

| Component | Required relationship to the schema |
|---|---|
| `ConfigurationValidator` | Consumes rules, context, nested contracts and constraints; performs no mutation. |
| `ConfigurationService` | Uses the same schema for Define/Set/Load/Commit/Import/Apply admission; does not bypass validation on alternate APIs. |
| `ConfigurationContext` | Supplies stable identifiers for application, environment, platform, profile and scope identities; context matching is consistent. |
| `ConfigurationValue` | Supplies canonical typed values and equality semantics. |
| `ConfigurationPath` | Supplies parsing, canonical identity, segment validation and stable string representation. |
| Serializer/deserializer | Persists enough schema/format metadata to choose the correct validation and migration path. |
| Migration subsystem | Executes registered migration implementations transactionally and validates the target result. |
| Profile store | Validates profile values against the active schema and context before preview/commit. |
| File and memory stores | Do not invent schema defaults or bypass service-level validation. |
| Recovery/backup | Validates recovered candidate snapshots before publication. |
| Diagnostics/audit | Reports schema failures without disclosing secret values. |
| Editor adapters | Discover metadata through authorized service APIs; do not treat schema metadata as permission to read or write. |
| Higher-level systems | Register owned settings through Foundation contracts and identify their owner; do not embed a parallel schema engine. |

Any change to a public field or semantic rule must be reviewed against all these consumers.

---

## 13. Required tests and acceptance criteria

Tests must prove behavior, not merely the existence of test files. The active test matrix and CMake targets must agree.

### 13.1 Unit — schema construction

- valid rule registration and lookup;
- empty, malformed and duplicate paths;
- canonical type aliases and unknown types;
- invalid defaults, enum values and duplicate enum entries;
- finite/inverted numeric bounds and precision edges;
- string length, malformed UTF-8, Unicode code-point counting;
- invalid patterns, supported formats and unsupported format names;
- nested required properties, unknown properties, item schemas, uniqueness and limits;
- cyclic and over-depth nested definitions;
- invalid constraints, missing paths, wrong operand types and duplicate/contradictory relationships;
- migration version invariants, duplicate IDs, branching, cycles and missing migration paths;
- contract/minimum-reader version invariants;
- production metadata and explicit exception rationale;
- revision increments exactly once on success and never on failed/no-op mutations.

### 13.2 Unit — validator parity

- each type and scalar constraint;
- context matching for every application/environment/platform/feature dimension;
- project/user/organization scope identity;
- required values only when applicable;
- nested recursive errors with exact paths;
- all four cross-setting constraint kinds;
- open and closed schema behavior;
- no mutation/default insertion;
- secret-safe error messages;
- deterministic validation results.

### 13.3 JSON Schema conformance

- parse generated output using an independent Draft 2020-12 validator;
- validate schema syntax and reference resolution;
- compare runtime and exported behavior for equivalent fixtures;
- nested arrays/objects and required properties;
- constraints and unknown keys;
- context-dependent extensions;
- numeric precision and escaping;
- stable output across equivalent insertion orders;
- export failure is distinguishable from valid output.

### 13.4 Integration

- service writes and commits use the same schema contract;
- loading/import/profile activation rejects invalid persisted values;
- changing to a closed schema is atomic in the presence of legacy unknown keys;
- migration runs on a candidate snapshot and commits only after target validation;
- backup/recovery candidates are validated before publication;
- schema changes invalidate relevant validation/cache results;
- package consumer can include and use the installed public header.

### 13.5 Concurrency and failure recovery

- concurrent read-only validation against a frozen schema;
- schema replacement while readers retain a previous immutable snapshot;
- no dangling pointers or references across publication;
- failed registration leaves the schema and revision unchanged;
- allocation/serialization failures do not publish partial schema state;
- stress tests with large rule sets and bounded nested structures;
- adversarial pattern and deeply nested input tests respect resource limits.

### 13.6 Security

- no secret values in exported schema, diagnostics or errors;
- untrusted pattern and nested-schema resource limits;
- no scope confusion across project/user/organization/tenant context;
- no implication that sensitivity metadata grants authorization;
- malformed serialized schema cannot bypass runtime validation.

### 13.7 Test reporting

Report only tests actually executed, with exact target, platform, command and result. A source file existing in the repository is not proof that its test ran. Do not claim Windows/MSVC, Android device, sanitizer, concurrency or stress success without a corresponding execution record.

---

## 14. Performance and scalability

The schema should scale to large Foundation and application contracts without unpredictable validation cost.

- Rule lookup should be indexed by canonical path rather than requiring a full linear scan for every value.
- Constraint evaluation should be indexed by trigger path where useful.
- Immutable published schema snapshots may precompute normalized types, compiled patterns, path indexes and export metadata.
- Cache keys must include schema revision/identity and validation context dimensions that affect applicability.
- Avoid recompiling regular expressions on each validation.
- Bound schema size, rule count, nested depth, pattern size, array sizes and total validation work when definitions or values can be externally influenced.
- Measure before optimizing; benchmarks must include realistic rule counts and nested values.

Any optimization must preserve deterministic behavior and exact validation semantics.

---

## 15. Documentation and source-of-truth policy

- This file documents the public header's intended contract.
- `src/Schema/ConfigurationSchema.cpp` owns non-template implementation.
- `src/Validation/ConfigurationValidator.cpp` owns runtime value validation.
- `Schemas/configuration.schema.json` describes the serialized schema-definition document format; it is not the same thing as a generated schema for a particular application's configuration.
- `Documentation/TECHNICAL_CONTRACTS.md` defines module-wide technical guarantees.
- `Documentation/DECISIONS.md` records architectural decisions and their rationale.
- `Tests/TEST_MATRIX.md` and `Tests/CMakeLists.txt` define active test coverage and build registration.
- `README.md` explains the module's product-level purpose and integration.

When these documents conflict, do not silently choose whichever is easiest to implement. Resolve the conflict through a reviewed contract change and update all affected artifacts together.

---

## 16. Target public API shape

The following is a conceptual contract checklist, not a demand to copy a specific declaration verbatim. Preserve established names and source compatibility where possible.

- Strongly documented enums for sensitivity, scope, mutability, apply policy and constraint kind.
- A recursively composable nested-rule type with bounded, validated structure.
- A rule type with identity, type, defaults, scalar constraints, applicability, governance metadata, deprecation and nested contract.
- A constraint type with explicit trigger, target, kind and optional comparison operand.
- A migration descriptor type with stable identity and version transition.
- A schema type that supports:
  - atomic rule/constraint/migration registration;
  - full consistency validation;
  - production-contract validation;
  - contract/minimum-reader version management;
  - open/closed unknown-key policy;
  - deterministic rule/constraint/migration inspection;
  - canonical path lookup;
  - immutable publication or an explicitly documented safe mutation model;
  - structured JSON Schema export errors and deterministic output.

The public API must not grow into a generic scripting engine, arbitrary callback registry, persistence layer or authorization provider.

---

## 17. Known implementation observations at the inspected revision

The following are observations about the inspected `main` revision, not the desired final design:

1. The public header currently groups rule, nested-rule, constraint, migration and schema declarations in one header. Its compact formatting and sparse API documentation make the contract harder to review than necessary.
2. The implementation already checks several root-rule invariants, duplicate paths, constraint references, migration descriptors, finite numeric limits, defaults and nested depth. These are useful foundations, but they do not establish full parity across all contract dimensions.
3. Nested rules currently model type, required child properties, unknown-property rejection, arrays, uniqueness and item-count limits. They do not expose the full scalar constraint set available on root rules.
4. The current nested validator does not demonstrate cycle-safe schema registration or a comprehensive resource budget.
5. Current `email` and `uri` checks are heuristic. They must not be described as standards-compliant format validation.
6. The current `Find()` implementation scans the rule vector. The exposed references and collection accessors require an immutable/single-writer lifecycle or a stronger concurrency contract.
7. Current migration records are descriptors; they do not execute migration functions. A complete migration path must be implemented by the migration subsystem.
8. Current JSON Schema export is hand-built. Its path representation, nested semantics, format fidelity, conditional applicability, deterministic output and error reporting require conformance testing.
9. Current runtime validation and schema registration contain overlapping type/UTF-8 logic. Shared semantics should be centralized to prevent drift.
10. The companion schema-definition JSON document, generated per-application JSON Schema and runtime schema object are three related but distinct artifacts and must remain clearly distinguished.
11. The existing contract tests cover meaningful behavior, including nested structures, strict unknown-key policy, context scoping, production metadata, version descriptors and export. They do not, by themselves, prove every requirement in this specification or that the test executable was run on every supported platform.

These observations are deliberately bounded to the files inspected for this document. They are not a claim that every file in the repository has been exhaustively reviewed.

---

## 18. Delivery definition

The header is production-ready only when all of the following are true:

- public declarations are documented, coherent, portable and source/ABI changes are controlled;
- schema registration is atomic and rejects invalid or ambiguous definitions;
- nested and scalar semantics are complete and consistent;
- applicability and scope rules are precise;
- migration descriptors form a validated path and executable migration integration is proven separately;
- generated JSON Schema is standards-conformant and semantically faithful;
- schema publication and concurrent reads have a proven lifetime/thread-safety contract;
- service, persistence, profile, import, recovery and higher-level consumers cannot bypass validation;
- secrets and authorization remain enforced by their owning security components;
- unit, integration, concurrency, stress, failure-recovery and security tests are registered and actually executed on supported platforms;
- documentation, JSON schema-definition format, CMake, tests and package installation are updated together.

**The acceptance standard is behavioral proof and cross-component consistency, not the number of fields in the header or the length of its documentation.**
