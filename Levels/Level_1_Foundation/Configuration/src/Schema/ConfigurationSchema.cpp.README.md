# ConfigurationSchema.cpp — Canonical Schema Contract, Governance, and Export

> **Document type:** normative architecture and implementation contract  
> **Module:** `Levels/Level_1_Foundation/Configuration`  
> **Implementation unit:** `src/Schema/ConfigurationSchema.cpp`  
> **Public contract:** `include/GPlatform/Configuration/ConfigurationSchema.hpp`  
> **Primary collaborators:** `ConfigurationPath`, `ConfigurationValue`, `ConfigurationValidator`, `ConfigurationService`, schema-contract tests  
> **Target standard:** C++20  
> **Status vocabulary:** “MUST”, “MUST NOT”, “SHOULD”, and “MAY” express requirements, not a claim that every requirement is already implemented.

---

## 1. Mission and architectural ownership

`ConfigurationSchema.cpp` is the authoritative implementation of the in-memory configuration contract. It defines how rules are registered, how their declarations are checked for internal consistency, how cross-field constraints and version metadata are recorded, how the schema is inspected, and how the contract is exported to JSON Schema.

It is **not** a configuration value store, parser, serializer for runtime snapshots, profile loader, migration executor, authorization engine, or configuration applier. Those responsibilities belong to their dedicated components:

- `ConfigurationPath` owns canonical path parsing and path identity.
- `ConfigurationValue` owns the typed value model.
- `ConfigurationSchema` owns declarations and schema metadata.
- `ConfigurationValidator` evaluates actual values against a schema and a `ConfigurationContext`.
- `ConfigurationService` coordinates definitions, validation, snapshots, profiles, access policy, transactions, persistence, and application.
- `ConfigurationMigration` and snapshot-format migration code execute data transformations. A schema migration descriptor is metadata; it is not executable migration logic.
- `ConfigurationSerializer` and configuration stores own persisted snapshot encoding and decoding.
- `ConfigurationApply` owns prepare/commit/rollback of runtime consumers.

The schema implementation MUST remain a deterministic, side-effect-free domain component. It MUST NOT perform file I/O, environment-variable reads, platform API calls, network access, secret decryption, logging of configuration values, or runtime consumer callbacks.

## 2. Intended guarantees

A production-quality implementation of this translation unit MUST provide all of the following:

1. **One unambiguous contract:** each canonical configuration path has at most one rule.
2. **Fail-fast declaration checks:** invalid types, contradictory bounds, malformed patterns, invalid defaults, malformed nested structures, and invalid references are rejected before the schema is changed.
3. **Atomic registration:** a failed operation leaves rules, constraints, migrations, contract versions, and revision unchanged.
4. **Typed semantics:** integer, number, boolean, string, null, array, and object semantics agree with `ConfigurationValue` and the validator.
5. **Context-aware declarations:** scope, application, environment, platform, and feature metadata are retained as contract metadata and interpreted consistently by the validator.
6. **Explicit security metadata:** sensitivity, owner, category, mutability, apply policy, and production exception metadata survive schema export without exposing secret values.
7. **Bounded recursive schemas:** nested object/array declarations have deterministic depth and size limits and cannot cause unbounded recursion.
8. **Version governance:** contract version and minimum reader version are valid, monotonic, and exportable; migration descriptors are coherent and unambiguous.
9. **Portable export:** generated JSON Schema is valid JSON, conforms to the declared JSON Schema dialect, and represents all supported constraints without silently weakening them.
10. **Stable revision semantics:** every successful semantic mutation advances the schema revision exactly once; rejected or no-op mutations do not.
11. **Safe consumption:** callers can inspect a schema snapshot without receiving mutable aliases into schema-owned nested structures.
12. **Reproducibility:** identical schema state produces byte-for-byte identical export, independent of insertion order wherever the public contract defines order as irrelevant.

These guarantees are the target contract for this component. They are not a statement that a build or runtime verification has been performed.

## 3. Data model and rule semantics

### 3.1 ConfigurationRule

A rule describes one canonical key and its permitted value domain. The implementation MUST validate and preserve these dimensions:

| Dimension | Contract |
|---|---|
| `path` | Non-empty canonical `ConfigurationPath`; unique within the schema. |
| `expected_type` | Optional supported type; aliases normalize to one canonical JSON Schema type. |
| `default_value` | Optional typed value; MUST satisfy every applicable rule constraint. |
| `required` | Whether the key must exist when the rule applies to the active context. |
| `minimum`, `maximum` | Finite, ordered numeric bounds; only meaningful for integer/number values. |
| `minimum_length`, `maximum_length` | String length bounds measured in Unicode scalar values, not UTF-8 bytes. |
| `string_pattern` | A well-formed pattern with documented full-string matching semantics. |
| `format` | A named, explicitly supported string format with defined validation semantics. |
| `allowed_values` | Typed, unique enumeration values compatible with the declared type. |
| `nested` | Optional recursive object/array contract. |
| `scope` | Global, project, user, or organization scope. |
| `applications`, `environments`, `platforms`, `features` | Applicability filters; empty means unrestricted for that dimension. |
| `sensitivity` | Public, internal, confidential, or sensitive classification. |
| `mutability` | Mutable, immutable, or startup-only behavior. |
| `apply_policy` | Immediate, reload-required, or restart-required application semantics. |
| `owner`, `category`, `description`, `documentation` | Governance and discoverability metadata. |
| `translation_key`, `unit` | Presentation metadata; never changes value semantics. |
| `deprecated`, `replacement_path` | Deprecation lifecycle; replacement paths MUST resolve to a declared rule when strict production validation requires it. |
| `production_exception` | Explicit, non-empty, reviewable rationale for an approved exception to required governance metadata. |

A missing `expected_type` means that the declaration does not impose a root type restriction; it MUST NOT be silently converted into a guessed type. Constraints that require a type (numeric bounds, string bounds, pattern, format, or enum values) MUST either declare a compatible type or be rejected as ambiguous.

### 3.2 Canonical type vocabulary

The accepted aliases MUST normalize consistently:

- `null` → JSON Schema `null`
- `bool`, `boolean` → `boolean`
- `integer`, `int`, `int64` → `integer`
- `number`, `double`, `float` → `number`
- `string` → `string`
- `array` → `array`
- `object` → `object`

A `number` accepts integer and floating-point `ConfigurationValue` alternatives. An `integer` accepts only the integer alternative; it MUST NOT accept a floating-point value merely because it has no fractional component. Booleans MUST NOT be treated as numbers. Non-finite floating-point values MUST be rejected from defaults, enumerations, validation inputs, and export.

### 3.3 Numeric precision and bounds

Bounds MUST be finite and ordered (`minimum <= maximum`). The implementation MUST avoid converting 64-bit integers to `double` merely to compare them: values above the exact-integer range of IEEE-754 binary64 must retain correct integer semantics. Integer bounds SHOULD be represented or compared in a way that cannot lose precision. Floating-point JSON output MUST use round-trip-safe precision.

A bound of zero is a real bound and MUST be emitted. Optional values MUST be tested for presence, not truthiness.

### 3.4 String length, encoding, and patterns

String lengths are Unicode scalar-value counts. Invalid UTF-8 MUST be rejected whenever a string constraint requires Unicode interpretation; the schema layer MUST NOT silently count malformed byte sequences as characters. A production implementation SHOULD centralize UTF-8 validation and counting in one tested utility.

Pattern syntax MUST have a documented engine and dialect. Pattern validation at registration time MUST compile the pattern once or cache a compiled representation; validation MUST NOT repeatedly compile untrusted patterns for every value. Full-string versus substring matching MUST be explicit and identical between native validation and exported schema. Export MUST escape patterns as JSON strings correctly.

Formats such as email and URI MUST use real, documented validators or clearly defined deliberately limited formats. A superficial substring check MUST NOT be described as standards-compliant validation. If the native validator cannot faithfully represent a format in JSON Schema, export MUST preserve the distinction using a documented extension and MUST NOT claim stronger semantics than it enforces.

### 3.5 Defaults and enumerations

A default MUST satisfy type, numeric bounds, string constraints, format, enum membership, nested structure, and any local semantic constraints. The default is a schema declaration; adding a rule MUST NOT write it into a store. Runtime default materialization belongs to the service/resolution pipeline.

Enumeration entries MUST be type-compatible, finite where numeric, and unique under the value model's equality semantics. Object and array enumeration comparison MUST be deterministic and deep. Export MUST preserve JSON value types (a string default remains a string; an integer remains an integer).

## 4. Nested object and array contracts

A nested rule recursively describes a JSON-like value. It supports:

- declared object properties;
- required child properties;
- rejection or allowance of unknown object properties;
- array item schemas;
- unique array items;
- minimum and maximum array item counts;
- a finite maximum nesting depth.

The implementation MUST validate the complete nested declaration before attaching it to a root rule. It MUST reject invalid type names, duplicate or empty property names where prohibited by the path/property contract, contradictory item bounds, impossible combinations (for example, item-count constraints on a non-array node), and depth overflow.

Recursive validation MUST be bounded by the declared depth and a global defensive ceiling. It SHOULD also enforce limits on total visited nodes, object properties, array elements, and pattern length so adversarial input cannot cause excessive CPU or memory consumption.

Unknown-property behavior MUST be represented at every object node independently. An array's `items` schema MUST be emitted and validated recursively. `required` belongs to the containing object's property list, not to an unrelated sibling scope. Empty objects and empty arrays MUST have deliberate semantics and valid export.

The schema MUST own its nested declaration graph. Because the public model uses shared pointers for nested nodes, callers MUST NOT be able to mutate a registered schema through a retained pointer. Registration SHOULD deep-copy/normalize nested input into schema-owned immutable data; getters and rule copies exposed to external callers MUST not leak writable aliases.

## 5. Cross-field constraints

A `ConfigurationConstraint` relates a trigger path/value to a target path. Supported kinds are:

- **Requires:** when the trigger equals the configured value, the target must be present.
- **Forbids:** when the trigger equals the configured value, the target must be absent.
- **Equals:** when triggered, the target must be present and equal to `target_equals`.
- **NotEquals:** when triggered, the target must be present and not equal to `target_equals`.

Registration MUST verify that both paths exist, both compared values are compatible with their corresponding rule types, and the selected kind has exactly the operands it requires. It MUST reject contradictory, duplicate, self-referential, or otherwise unsupported constraints according to a documented policy. Constraint messages are diagnostic text only and MUST NOT leak values marked confidential or sensitive.

The validator is the authority that evaluates constraints against a concrete value set. Schema registration only checks the integrity of the constraint declaration. The exported JSON Schema MUST preserve trigger presence semantics: an absent trigger does not activate a condition; an active trigger MUST enforce target presence/absence/value as specified. Constraint ordering MUST be deterministic.

## 6. Schema version and migration metadata

The schema has a `contract_version` and `minimum_reader_version`.

- Both versions MUST be positive.
- Minimum reader MUST NOT exceed contract version.
- Contract version MUST NOT move backwards.
- A schema change that breaks compatibility MUST increment the contract version under the module's versioning policy.
- The minimum reader version communicates the oldest reader that can safely interpret the contract; it is not a substitute for runtime feature negotiation.

Each migration descriptor MUST have a stable non-empty identifier, a positive source version, a strictly greater target version, and a target no newer than the contract version. The graph MUST be deterministic and unambiguous. A single source version MUST NOT have competing outgoing migrations unless a future explicit branching model is introduced. Duplicate identifiers MUST be rejected.

Descriptors document the migration graph; they do not execute data transformation. Executable migrations belong to the migration subsystem and MUST be tested independently for idempotency, rollback/failure behavior, preservation of secrets, and persistence compatibility. Export MUST include descriptors in stable order.

## 7. Registration, mutation, and revision rules

Every mutating API follows a validate-then-commit sequence:

1. Validate all arguments and references without modifying schema state.
2. Normalize aliases and canonical metadata.
3. Construct the complete candidate state.
4. Check cross-entry invariants (uniqueness, references, version graph, production governance where applicable).
5. Commit the candidate atomically.
6. Advance revision exactly once.

On failure, the original schema MUST remain byte-for-byte semantically unchanged. No partially appended rule, constraint, or migration is permitted. A no-op setter MUST return success without advancing revision. Revision overflow MUST be detected; it MUST NOT wrap to zero or make an old revision appear current.

The schema object itself is a value object and is not inherently thread-safe. The owner (normally `ConfigurationService`) MUST protect concurrent mutation and snapshot creation with its synchronization policy. Validation and export SHOULD operate on a stable copied snapshot, not while another thread can mutate the same schema.

A pointer returned by `Find` is valid only while the schema remains unchanged and alive. Callers MUST NOT retain it across mutation or concurrent access. Prefer stable rule copies or immutable snapshots for asynchronous consumers.

## 8. Production governance

Production schema validation MUST require, for every production rule:

- a non-empty functional owner;
- a non-empty category;
- a meaningful description or documentation reference;
- a valid sensitivity, scope, mutability, and apply policy;
- a clear applicability declaration where the key is platform/application specific;
- a valid replacement target for deprecated rules when a replacement is declared;
- an explicit, reviewable exception if a required governance field is intentionally omitted.

Whitespace-only metadata is empty. An exception MUST NOT become a blanket bypass: it must identify the reason, owner/review authority, and intended scope in the project's governance process.

Schema metadata is not authorization. Owner, sensitivity, scope, and applicability labels do not grant access. `ConfigurationService` and its policy provider remain responsible for authorization, secret handling, audit, and production-mode locking. Export MUST never include actual secret values; it may include classification metadata needed by tooling.

## 9. JSON Schema export contract

`ToJsonSchema()` exports a standards-based JSON Schema document using the declared 2020-12 dialect. The output MUST:

1. Be syntactically valid UTF-8 JSON for every valid schema.
2. Escape quotes, backslashes, control characters, and Unicode safely.
3. Use deterministic property and metadata ordering.
4. Preserve types, defaults, enum values, numeric/string/array bounds, nested properties, required keys, unknown-property policy, and conditional constraints.
5. Include the contract title/version and minimum-reader metadata.
6. Export GPlatform-specific metadata as namespaced extension properties (for example, `x-gplatform-owner`), without pretending extensions are standard JSON Schema keywords.
7. Represent a closed schema using `additionalProperties: false`; an open schema must remain explicitly open.
8. Avoid emitting malformed fragments or silently dropping an unsupported construct.
9. Return a typed error from a result-bearing export API when a valid export cannot be produced. An empty string alone is not an adequate production diagnostic.

Root rule paths are configuration keys, not automatically nested JSON pointers. Export MUST document whether a dotted path such as `renderer.mode` means one literal property name or a nested object path. Native validation, export, examples, and import tooling MUST use the same interpretation. The implementation MUST NOT silently reinterpret a canonical path during export.

Conditional constraints MUST use correct JSON Schema conditional semantics. A condition MUST be scoped so that unrelated properties are not accidentally required, and required-property checks MUST apply at the correct object level. If the exported document is intended to validate the same root object as `ConfigurationValidator`, parity tests MUST prove that equivalence for supported features.

### 9.1 Export stability and failure handling

The exporter SHOULD be decomposed into small helpers for JSON string escaping, typed value serialization, nested schema serialization, metadata serialization, and constraint serialization. Each helper MUST report failure rather than emitting partial JSON. The top-level exporter MUST build into a temporary buffer and publish only a complete document.

The exporter MUST handle empty schemas, empty metadata arrays, deeply nested values at the maximum allowed depth, large integers, floating-point edge cases, and arbitrary valid UTF-8 text. It MUST reject invalid UTF-8 where required by the output contract and MUST never emit NaN or Infinity as JSON numbers.

## 10. Integration boundaries and data flow

The intended flow is:

1. Module/bootstrap code constructs a schema from code-owned declarations or a trusted schema-definition document.
2. Each declaration is registered and checked atomically.
3. Bootstrap validates the complete production contract and locks schema mutation before serving requests.
4. `ConfigurationService` takes a stable schema snapshot and passes it to `ConfigurationValidator`.
5. The validator checks type, default policy, bounds, enums, nested values, context applicability, required values, and cross-field constraints.
6. The service applies authorization and secret policy independently of schema validity.
7. The service coordinates transaction, persistence, audit, and runtime application.
8. Tooling may request JSON Schema export for editors, diagnostics, documentation, and interoperability; exported metadata is descriptive and does not replace runtime enforcement.

Schema validation MUST occur before persistence or application of a candidate configuration. A failed schema check MUST leave the current live snapshot, persisted revision, and runtime consumers unchanged. The schema module MUST not itself commit values or trigger runtime changes.

## 11. Error contract

Errors MUST be actionable, stable, and safe. They SHOULD identify:

- the failing rule path or constraint identifier;
- the category of error (invalid argument, invalid path, duplicate, type mismatch, range violation, unsupported format, invalid nested declaration, invalid version, missing reference, export failure);
- a stable machine-readable error code;
- a concise human-readable explanation.

Errors MUST NOT include actual confidential/sensitive values, secret plaintext, authentication material, or unredacted serialized snapshots. Error wording may evolve, but callers SHOULD branch on error codes, not message strings.

## 12. Required verification matrix

The schema contract test target is registered in `Tests/CMakeLists.txt`. The following cases define the required behavioral coverage. Each test MUST assert both the returned result and the absence of unintended state mutation.

### Registration and atomicity
- valid rule registration and lookup;
- empty and malformed paths;
- duplicate paths, including equivalent canonical paths;
- unsupported and aliased type names;
- failed registration leaves rule count and revision unchanged;
- no-op setters do not increment revision;
- revision overflow handling;
- invalid constraint references and operand types;
- duplicate/ambiguous migration source and identifier;
- invalid contract/minimum-reader version transitions.

### Type and value semantics
- every supported `ConfigurationValue` alternative;
- integer versus floating-point distinctions;
- boolean is not numeric;
- finite and non-finite floating-point values;
- large 64-bit integer bounds and export;
- enum compatibility, deep equality, duplicate detection;
- default satisfies all declared constraints;
- defaults are not materialized into stores by schema registration.

### Text and nested data
- UTF-8 ASCII, multibyte, supplementary-plane, invalid, truncated, and overlong sequences;
- code-point length boundaries;
- pattern syntax, escaping, and full-string parity;
- format validation and export parity;
- nested object required properties;
- unknown-property policy at every nesting level;
- array item validation, unique items, min/max items;
- maximum accepted depth and one level beyond;
- adversarial node counts and oversized patterns;
- shared-pointer alias mutation cannot alter a registered schema.

### Constraints and export
- Requires, Forbids, Equals, and NotEquals;
- absent trigger, matching trigger, and non-matching trigger;
- correct target presence semantics;
- JSON escaping for all control characters and quotes;
- valid JSON parsed by an independent JSON parser;
- generated schema validated by a Draft 2020-12 implementation;
- native-validator/export parity for every supported feature;
- deterministic output across equivalent declaration orderings;
- export failure never returns a partial document.

### Governance and integration
- complete production metadata accepted;
- whitespace-only metadata rejected;
- explicit exception accepted only under documented policy;
- deprecated replacement path checked;
- sensitivity metadata exported without values;
- schema locked after production activation by the service;
- validator rejects invalid candidate configuration before service commit;
- concurrent snapshot/export against schema mutation is protected by owner synchronization.

### Build and packaging
- schema source compiled into `GPlatformConfiguration`;
- public header compiles for a downstream consumer;
- Windows and Android build configurations compile the same portable schema implementation;
- installed-package consumer can link and use schema APIs;
- no platform-specific API leaks into this translation unit.

The existence of a test source or CTest registration is not evidence that the test was executed. Test results must be reported only after an actual run on the stated platform/toolchain.

## 13. Performance and resource limits

Schema construction is typically a startup/control-plane operation; correctness and bounded behavior take priority over micro-optimizing registration. Nevertheless:

- rule lookup SHOULD use an indexed path map while preserving deterministic iteration/export;
- duplicate checks SHOULD be near constant-time;
- compiled patterns SHOULD be reused;
- recursive validation/export MUST be bounded;
- large schemas SHOULD avoid repeated full scans for every constraint;
- exporter allocations SHOULD be predictable and avoid repeated concatenation of large intermediate strings.

Any index is derived state. It MUST be updated atomically with the authoritative rule collection and MUST never become a second source of truth.

## 14. Security and privacy requirements

- Treat schema-definition documents as untrusted input unless their provenance is explicitly trusted.
- Bound pattern length, recursion, property count, enum count, and serialized output size.
- Do not execute arbitrary code from schema metadata.
- Do not use schema owner or scope metadata as a substitute for authorization.
- Never log defaults or allowed values for confidential/sensitive rules if those values can reveal credentials or personal data.
- Do not include secret material in JSON Schema exports, diagnostics, exceptions, or test failure output.
- Ensure error messages and exported descriptions are safe for the intended audience.
- Preserve classification when rules are copied, exported, filtered, or adapted for UI tooling.

## 15. Change discipline

Changes to this file MUST be reviewed together with:

- `include/GPlatform/Configuration/ConfigurationSchema.hpp` for public API and data-model compatibility;
- `src/Validation/ConfigurationValidator.cpp` for runtime enforcement parity;
- `Tests/Unit/ConfigurationSchemaContractTests.cpp` and `Tests/CMakeLists.txt` for executable coverage;
- `Schemas/configuration.schema.json` for the schema-definition document contract, where relevant;
- `Documentation/TECHNICAL_CONTRACTS.md` and `Documentation/DECISIONS.md` when architecture or compatibility decisions change;
- `ConfigurationService.cpp` for snapshot, revision, production lock, and lifecycle integration;
- CMake/install/package declarations when public API or source layout changes.

Do not add a second schema registry, duplicate validator, hidden global schema, platform-specific schema implementation, or a second source of defaults. Do not move schema logic into the service or public header merely to bypass the module boundary.

## 16. Definition of done

This component is ready for production use only when:

- the public model and implementation agree on all semantics;
- rule, constraint, nested-rule, and migration registration are atomic;
- type, precision, UTF-8, pattern, format, and default behavior are deterministic;
- native validation and JSON Schema export have demonstrated parity for the supported subset;
- production governance is enforceable at bootstrap and remains immutable after activation;
- consumers receive safe immutable snapshots;
- all required tests are implemented, built, and actually executed on supported toolchains;
- Windows and Android builds and the installed-package consumer are verified;
- errors are structured and never disclose protected values;
- documentation, tests, schema-definition JSON, and implementation evolve together.

A feature is not complete because its struct field or test filename exists. Completion requires a real call path, enforcement, and evidence from executed tests.

---

## 17. Related source map

| Resource | Responsibility |
|---|---|
| `include/GPlatform/Configuration/ConfigurationSchema.hpp` | Public schema types and API |
| `src/Schema/ConfigurationSchema.cpp` | Rule/constraint/migration registration, metadata checks, JSON Schema export |
| `include/GPlatform/Configuration/ConfigurationPath.hpp` / `src/Core/ConfigurationPath.cpp` | Canonical path representation |
| `include/GPlatform/Configuration/ConfigurationValue.hpp` / `src/Values/ConfigurationValue.cpp` | Typed value model |
| `include/GPlatform/Configuration/ConfigurationValidator.hpp` / `src/Validation/ConfigurationValidator.cpp` | Runtime value validation |
| `src/Core/ConfigurationService.cpp` | Schema ownership, service lifecycle, snapshots, production activation |
| `Tests/Unit/ConfigurationSchemaContractTests.cpp` | Schema contract assertions |
| `Tests/CMakeLists.txt` | CTest target registration |
| `Schemas/configuration.schema.json` | Contract for schema-definition documents |
| `Documentation/TECHNICAL_CONTRACTS.md` | Cross-component technical guarantees |
| `Documentation/DECISIONS.md` | Accepted architecture and compatibility decisions |

## 18. Scope note

This document specifies the intended engineering contract for `ConfigurationSchema.cpp`. It deliberately describes the required end state rather than treating current implementation details as normative. It does not claim that every listed guarantee is currently present, that every test has run, or that Windows/Android builds have been verified. Those claims require separate code review and execution evidence.
