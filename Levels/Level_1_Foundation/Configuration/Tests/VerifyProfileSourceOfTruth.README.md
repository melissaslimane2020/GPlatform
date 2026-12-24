# VerifyProfileSourceOfTruth.cmake — Contract and Design Specification

## 1. Purpose

`VerifyProfileSourceOfTruth.cmake` is the repository-level architecture guard for the four **legacy runtime-profile migration fixtures** owned by the Level 1 Configuration module:

- `Development.cfg`
- `Editor.cfg`
- `Player.cfg`
- `Production.cfg`

Its responsibility is to make profile ownership and migration-fixture uniqueness mechanically enforceable. It must prevent repository layout drift from creating competing copies, accidental legacy lookup paths, or ambiguous fixture contents.

This script is a **static repository contract check**. It is not the runtime profile loader, the Configuration schema validator, a profile importer, a migration engine, or proof that a profile has been applied to a running application.

The intended canonical owner is:

`Levels/Level_1_Foundation/Configuration/Profiles/`

These four `.cfg` files are compatibility fixtures in the legacy `key=value` format. They are not typed production Profiles, are not the source of schema defaults, and must never silently become an alternate runtime configuration database.

## 2. Architectural source-of-truth rules

The following ownership boundaries are normative.

### 2.1 One owner for the four migration fixtures

Exactly one repository location owns each canonical fixture: the Level 1 Configuration Profiles directory above. No root-level `Config` directory, duplicate profile copy, generated source-tree copy, or consumer-specific mirror may become another authority.

The guard must resolve filesystem paths before comparing them. Comparisons must be based on normalized/real paths rather than string prefixes, so similarly named sibling directories cannot pass as descendants. Symlinked paths must not provide a route around the ownership rule.

The binary/build tree is not a source owner. Generated copies under the explicitly supplied binary root must be excluded from source-ownership duplicate checks, while paths outside that root remain subject to the contract. A missing, unreadable, or unresolvable required root is a hard failure, not a reason to skip validation.

### 2.2 Android profiles are a different domain

Android emulator, device, profiler, and application-template JSON profiles belong to their own Level 2 domain. They are not duplicates of these four Level 1 legacy runtime fixtures merely because they contain the word “profile” or describe a runtime environment.

The guard must identify the four exact legacy fixture filenames and must not ban unrelated profile formats or domain-owned files. Any future extension of the canonical fixture set must be an explicit reviewed change to this contract, not a broad filename wildcard that accidentally captures other systems.

### 2.3 No legacy Config-directory consumers

Repository source and build/configuration inputs must not retain hard-coded references to the retired repository-root `Config` profile location. The guard should inspect the repository's relevant text inputs with a documented, maintainable file-type policy.

The scan must:
- cover C/C++ source and headers, CMake files, scripts, project/build metadata, and other text formats that can select or construct profile paths;
- exclude the guard itself to avoid self-matching;
- exclude generated files under the supplied binary root;
- avoid treating arbitrary prose, unrelated identifiers, or Android domain data as a forbidden runtime consumer;
- report the offending file and matching evidence;
- fail closed if a required scan root cannot be inspected.

A source scan is a defense-in-depth check, not a complete C++ semantic analysis. Runtime consumers must additionally be tested through their actual APIs and integration paths.

## 3. Inputs and execution contract

The script is invoked in script mode with CMake 3.20 or newer and requires these caller-provided inputs:

| Variable | Meaning | Required behavior |
|---|---|---|
| `REPOSITORY_ROOT` | Root of the checked-out GPlatform source tree | Must exist and resolve to a directory |
| `BINARY_ROOT` | Build/output tree associated with the check | Must exist and resolve to a directory |
| `PROFILE_DIRECTORY` | Directory the caller claims is the fixture owner | Must resolve to the canonical Level 1 Profiles directory |

All three inputs are mandatory. Missing, empty, invalid, or inconsistent inputs must terminate with a concise actionable `FATAL_ERROR`. The script must not silently substitute the current working directory or infer a different owner.

The canonical directory is derived from `REPOSITORY_ROOT`, never trusted from the caller. The caller-supplied `PROFILE_DIRECTORY` is checked against that derived path.

A canonical CTest registration should pass explicit paths and use the module's source/build roots. The test must be registered only when the Configuration test suite is enabled, and its name should clearly communicate that it verifies repository ownership/source-of-truth invariants.

## 4. Fixture format and structural invariants

Each canonical fixture must be present, readable, and parseable as the documented legacy `key=value` migration format.

The parser contract is:

1. Blank lines are ignored.
2. Full-line comments beginning with `#` or `;` after leading whitespace are ignored.
3. Every other non-empty line must contain a key/value separator.
4. Keys are trimmed, non-empty, and unique within the file.
5. Values are trimmed according to the legacy format contract; the check must not silently reinterpret quoting, escaping, or inline comments that the runtime importer does not support.
6. Duplicate keys are a hard failure even if the duplicate values are equal.
7. Malformed records, empty keys, unreadable files, and missing files are hard failures.
8. The parser must not evaluate the fixture as CMake code.

The fixture identity key `runtime.profile` must occur exactly once and equal the filename's declared profile identity. The expected identity mapping is:

| File | Required `runtime.profile` |
|---|---|
| `Development.cfg` | `Development` |
| `Editor.cfg` | `Editor` |
| `Player.cfg` | `Player` |
| `Production.cfg` | `Production` |

The allowed-key contract must be explicit and profile-specific. The check must reject unknown keys and missing required keys; it must not merely compare the total number of keys, because equal counts can conceal one missing and one unexpected key. Any intentional schema change must update the expected key contract and fixture together.

Values whose semantics are numeric, boolean, enumerated, or otherwise constrained must be validated as values, not just as non-empty strings. Diagnostics must identify the profile and key without obscuring the offending value. If a value may be sensitive in a future fixture format, diagnostics must redact it.

## 5. Relationship to the Configuration schema and runtime

This script protects repository layout and the integrity of the legacy fixture inputs. It does **not** define defaults or determine effective configuration.

The authority chain is:

1. `ConfigurationSchema` owns each setting's contract and declared default value.
2. The host supplies the execution context, including application, environment, platform, and features.
3. `ConfigurationResolver` combines providers/layers using the documented precedence and enforced-policy rules, and exposes provenance.
4. `ConfigurationProfileStore` owns typed Profile records, validation, comparison, import preview/commit, and versioned migration behavior.
5. Legacy `.cfg` fixtures are read only through an explicit compatibility conversion path into the current closed schema.
6. The service/store transaction and apply lifecycle determine whether validated changes are persisted and applied.

Consequences:

- A fixture name must not implicitly select or mutate `ConfigurationContext.environment`.
- The four fixtures must not duplicate schema defaults merely for convenience. They contain only deliberate compatibility overrides.
- A fixture must not bypass schema validation, type conversion, scope checks, policy checks, authorization, revision checks, or the import preview/commit boundary.
- No component may read these files as an independent live configuration source after migration.
- A passing static check does not prove that an importer, ProfileStore, Resolver, or runtime consumer behaves correctly.

The authoritative decision record for this boundary is DEC-010 in `Documentation/DECISIONS.md`. The module's technical-contract and test-matrix documents define adjacent implementation and test boundaries; this README must remain consistent with them.

## 6. Required ownership and duplicate-detection behavior

The guard must discover candidate copies for each of the four exact fixture names throughout the repository source tree, not just in a hand-picked list of known directories.

For every candidate:
- resolve its real path;
- determine whether it is inside the binary root using a path-aware prefix check;
- ignore only candidates proven to be generated under that binary root;
- otherwise require exact equality with the corresponding canonical fixture path.

It must reject:
- a repository-root `Config/` directory;
- a second copy under another module or legacy directory;
- a copy in a source-controlled generated/cache directory;
- a symlink alias that resolves to a non-canonical source location;
- a caller-supplied alternate profile directory;
- a missing canonical fixture.

It must not reject:
- unrelated profile files with different names or formats;
- Level 2 Android emulator/device/profiler profiles;
- build outputs proven to be within the supplied binary root.

## 7. Failure model and diagnostics

Every failed invariant must stop the script with a non-zero CMake result. Diagnostics should be deterministic, concise, and actionable.

A failure message should state:
- the invariant that failed;
- the profile name or offending path/key, where applicable;
- the expected canonical location or expected contract;
- the actual conflicting location/value when safe to disclose;
- the corrective action, such as moving the fixture, removing a duplicate, fixing a malformed entry, or updating the reviewed key contract.

The script must not:
- rewrite, delete, move, or normalize repository files;
- generate replacement fixtures;
- silently repair malformed content;
- modify source files;
- depend on network access, GitHub state, or the current branch name;
- convert a failed inspection into a warning or success.

A successful run should emit one clear status line confirming only the invariants actually checked. It must not claim runtime import, schema, migration, or application success.

## 8. Verification matrix

The contract should be maintained against positive and negative cases. The following cases define the expected behavior of the guard and are suitable for isolated temporary-repository tests.

| Case | Expected result |
|---|---|
| Canonical directory and all four valid fixtures | Pass |
| Missing one required input variable | Fail |
| Nonexistent repository, binary, or profile directory | Fail |
| Caller points to a non-canonical profile directory | Fail |
| Root-level `Config` directory exists | Fail |
| Duplicate `Development.cfg` in another source directory | Fail |
| Duplicate fixture through a symlink | Fail |
| Duplicate fixture under the binary root only | Ignore as generated output |
| Missing canonical fixture | Fail |
| Malformed non-comment line | Fail |
| Empty or duplicate key | Fail |
| Missing or incorrect `runtime.profile` identity | Fail |
| Unknown key | Fail |
| Missing required key | Fail |
| Incorrect constrained value | Fail |
| Legacy `Config/` path reference in a supported source/build input | Fail |
| Same text in an excluded generated build file | Ignore |
| Android Level 2 JSON profile with unrelated name | Pass |
| Unrelated file containing the word “Profile” | Pass |

Negative cases should run against disposable fixture trees. They must never mutate the developer's checkout or depend on the real repository being temporarily corrupted.

## 9. CMake and test-suite integration

The script is intended to run with:

```cmake
cmake -DREPOSITORY_ROOT=<source-root> \
      -DBINARY_ROOT=<binary-root> \
      -DPROFILE_DIRECTORY=<canonical-profile-directory> \
      -P <path-to-VerifyProfileSourceOfTruth.cmake>
```

The Configuration test suite should register it through `add_test` and pass all three inputs explicitly. The test must be safe to execute repeatedly and independently of test order.

The check should remain fast enough for normal configure/CTest feedback. If repository-wide scanning becomes expensive, optimize traversal and file filtering without weakening the ownership contract or silently dropping supported source formats.

## 10. Scope boundaries: what this check cannot prove

A successful result does not prove any of the following:

- that a `.cfg` fixture is imported by a live application;
- that its keys exist in the current `ConfigurationSchema`;
- that schema defaults or nested constraints are correct;
- that profile format migrations are lossless;
- that profile inheritance, comparison, or resolution is correct;
- that authorization, tenant isolation, or secret redaction is correct;
- that Resolver precedence or provenance is correct;
- that save/restore is atomic or crash-safe;
- that a Windows or Android runtime consumes the intended values;
- that any platform build, unit test, integration test, or device test passed.

Those guarantees belong to dedicated Configuration unit, integration, security, migration, recovery, and platform tests. The Test Matrix must classify active and archived sources accurately. Do not cite this static guard as evidence for behavior outside its scope.

## 11. Maintenance and change-control rules

Update this contract whenever the canonical fixture set, ownership path, legacy syntax, supported source-file scan policy, or CMake invocation changes.

A change to the four fixture contents must be reviewed against:
- DEC-010 and the schema-default ownership rule;
- the closed schema accepted by the migration path;
- the runtime profile identity;
- the profile-specific allowed-key and value contract;
- the relevant ProfileStore/import/migration tests.

A new profile format or new platform profile family must receive an explicit owner and separate contract. Do not broaden this guard to all files called “profile”.

The README documents the intended invariant, not a claim that every desirable check is already implemented. Any difference between this specification and the script's actual behavior must be reported and addressed as an implementation gap; documentation must never be used to imply that an unimplemented check has passed.

## 12. Acceptance criteria

This guard is fit for purpose when all of the following are true:

1. It has one explicit canonical Level 1 owner for the four legacy fixtures.
2. It rejects all source-tree duplicates and alternate legacy ownership paths.
3. It excludes only verified generated content under the supplied binary root.
4. It distinguishes Level 1 legacy fixtures from Level 2 Android profile domains.
5. It validates fixture syntax, identity, unique keys, required keys, allowed keys, and constrained values.
6. It detects legacy path consumers across the declared repository text-input policy.
7. It fails closed on invalid inputs and inspection errors.
8. It is read-only, deterministic, and safe for repeatable CTest execution.
9. Its diagnostics identify the exact invariant and corrective action.
10. Its success message makes no claim beyond static repository/fixture invariants.
11. Dedicated tests cover both passing and failing cases without modifying the real checkout.
12. Its documented scope remains aligned with DEC-010, the Configuration Test Matrix, and the actual CMake registration.

---

**Governing principle:** there must be one canonical owner for the four Level 1 legacy runtime-profile migration fixtures, one schema authority for setting contracts and defaults, and one runtime Configuration pipeline for validation, resolution, authorization, persistence, and application. This script protects the first boundary; it must never pretend to replace the others.
