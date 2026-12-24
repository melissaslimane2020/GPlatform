# Legacy Key/Value Preflight Tool

## 1. Purpose

`check_legacy_key_value.py` is the command-line structural preflight for the retired, line-oriented `key=value` configuration interchange format retained solely for controlled compatibility and migration.

Its responsibility is deliberately narrow: determine whether a legacy text file is structurally readable under the documented interchange grammar before the file is handed to the Configuration migration pipeline. It is not a configuration service, a schema engine, a profile loader, a policy evaluator, or an import/commit mechanism.

This document defines the required product contract and intended behavior of the tool. It is not a claim that every requirement below is already implemented or tested by the current Python script.

## 2. Architectural position

The tool belongs to **Level 1 — Foundation / Configuration** because it protects the boundary between historical configuration data and the modern typed configuration model.

The intended flow is:

1. A trusted host selects a known legacy fixture or an explicitly supplied migration input.
2. This tool performs a deterministic, read-only structural preflight.
3. The host resolves the file against a closed, application-owned schema and explicit migration mapping.
4. The modern Configuration validator checks types, required values, allowed keys, constraints, environment/context applicability, and cross-setting rules.
5. The service presents a reviewable import preview, including diagnostics and proposed changes.
6. An authorized caller commits the preview against the revision on which it was based.
7. The resulting typed configuration is persisted through the modern Configuration store and its applicable integrity, authorization, audit, and recovery controls.

Passing this preflight must never be interpreted as permission to import, proof of schema validity, or proof that a migration is safe. The host must not bypass schema validation, preview, authorization, revision checks, or commit controls.

The script must remain a small boundary utility. It must not link to, reimplement, or become an alternate source of truth for the C++ Configuration service.

## 3. Scope and non-goals

### In scope

- Read one explicitly named UTF-8 legacy file.
- Recognize the documented line-oriented record syntax.
- Ignore blank lines and documented full-line comments.
- Require a non-empty key and a key/value delimiter.
- Detect duplicate keys deterministically.
- Report structural errors with the input path and one-based line number.
- Return a process exit status suitable for scripts and build/test integration.
- Avoid modifying the input or producing an imported configuration artifact.

### Explicitly out of scope

The tool must not attempt to:

- Infer or validate value types, ranges, enumerations, defaults, or schema constraints.
- Decide whether a key is known, permitted, deprecated, or valid in a particular environment.
- Resolve Configuration layers, precedence, profiles, policy, principals, tenants, or runtime context.
- Perform migrations, silently rename keys, discard unknown keys, or repair malformed input.
- Read secrets from external stores, decrypt values, or authorize secret access.
- Save settings, update profiles, write backups, or commit an import.
- Treat a legacy `.cfg` fixture as a production typed Profile.
- Accept executable expressions, interpolation, includes, shell syntax, or arbitrary parser extensions.

These responsibilities belong to the modern Configuration service and the trusted host's explicit migration contract.

## 4. Input format contract

The format is intentionally simple and frozen for compatibility. It is not INI, TOML, YAML, JSON, or a shell language.

A file consists of zero or more physical lines. Each line is interpreted independently:

- Leading and trailing whitespace is ignored for classification and key extraction.
- An empty or whitespace-only line is ignored.
- A line whose first non-whitespace character is `#` or `;` is a full-line comment and is ignored.
- Every other line must contain the first `=` delimiter.
- The text before the first delimiter, after trimming surrounding whitespace, is the key.
- The key must not be empty.
- The text after the first delimiter is the value. It may itself contain additional `=` characters; the parser must not split it again.
- Duplicate keys are structural errors. Duplicate comparison is exact and case-sensitive unless a future, separately versioned migration contract explicitly changes that rule.
- The preflight must not silently normalize key spelling, case, punctuation, or internal whitespace.

Illustrative valid input:

```ini
# Development-only legacy fixture
renderer.backend = d3d11
network.endpoint = https://example.invalid/path?a=b
; optional setting
audio.enabled = true
```

Illustrative invalid input:

```ini
=missing-key
renderer.backend
audio.enabled = true
audio.enabled = false
```

The examples explain syntax only. They do not establish that the example keys are registered or that their values satisfy any Configuration schema.

## 5. Parsing and validation responsibilities

The preflight should be implemented as a small, deterministic sequence:

1. Validate the command-line argument count and usage.
2. Open the requested file as UTF-8 without modifying it.
3. Read and enumerate physical lines using one-based line numbers.
4. Classify blank lines and full-line comments.
5. Require a delimiter on each remaining line.
6. extract and validate the key according to the grammar.
7. Track previously encountered keys and reject duplicates.
8. Complete the scan before reporting success.
9. Emit a concise success summary only when every structural record passes.

The parser must preserve the value text after the delimiter as input data; it must not evaluate, interpolate, execute, or reinterpret it. It must not log values, because a legacy file may contain sensitive material even though this utility is not responsible for secret management.

A structural success means only that the file conforms to this narrow grammar. It does not mean that the file can be migrated.

## 6. Command-line interface

The stable baseline invocation is:

```bash
python check_legacy_key_value.py <configuration-file>
```

The tool should have a predictable, automation-friendly interface:

- Exactly one positional input path is required by the baseline interface.
- Usage errors must identify the expected invocation and return a non-zero status.
- The input path must be passed as an argument, not embedded in the script.
- Relative paths are interpreted relative to the caller's working directory.
- The tool must not change the caller's working directory.
- Standard output is reserved for a concise success summary.
- Standard error is used for usage, input, decoding, and structural diagnostics.
- Diagnostics must not include configuration values or secret contents.
- The script must not prompt interactively.

If options are added later, they must be documented, tested, backward-compatible, and must not change the meaning of the one-positional-argument invocation. A future machine-readable output mode must use a versioned, stable schema and must keep human-readable diagnostics separate from its data stream.

## 7. Diagnostics and exit behavior

Every structural diagnostic must identify:

- The supplied file path (or a stable display form of it).
- The one-based physical line number.
- The category of failure.
- A short explanation that does not reveal the value text.

The diagnostic categories should distinguish at least:

- Missing delimiter.
- Empty key.
- Duplicate key.
- Invalid or unreadable path.
- Invalid UTF-8 input.
- Invalid command-line usage.

The process contract should distinguish success from failure:

| Outcome | Required process result |
|---|---|
| Entire file passes structural preflight | Exit status `0` |
| Usage, I/O, decoding, or structural failure | Non-zero exit status |
| Unexpected internal failure | Non-zero exit status; no false success message |

For automation, the exact non-zero status values should be stable once formally published. Until then, callers must rely on zero versus non-zero and must not parse Python tracebacks as a machine protocol.

The tool must never print a success message before the complete file has passed.

## 8. Safety, privacy, and robustness

- Treat the input as untrusted data, even when it comes from a checked-in fixture.
- Never execute or import content from the configuration file.
- Never print values, full source lines, or secret-bearing excerpts in diagnostics.
- Do not modify, truncate, rewrite, or delete the input.
- Do not follow an application-specific migration instruction embedded in the file.
- Handle missing files, directories passed as files, permission failures, and invalid UTF-8 as controlled failures.
- Avoid unbounded diagnostic accumulation for very large malformed files; define and test a reasonable reporting policy.
- Ensure duplicate detection is deterministic and does not depend on hash iteration order.
- Do not claim protection against concurrent replacement or hostile filesystem races unless the implementation actually provides and tests that guarantee.
- Do not treat this utility as a security boundary for authorization or secret access. The trusted host and Configuration service remain responsible for those controls.

## 9. Integration rules for Configuration

The tool is a preflight component, not an importer. Integration must preserve the following invariants:

1. The four historical Development, Editor, Player, and Production `.cfg` files remain migration fixtures, not production Typed Profiles.
2. The host chooses the fixture and its migration schema explicitly; the file name must not silently select or override the runtime environment.
3. Only keys registered in the host's closed migration schema may proceed.
4. The modern validator remains authoritative for types, constraints, required settings, environment applicability, and cross-setting rules.
5. Unknown keys and invalid values must be reported explicitly; they must not be silently discarded or coerced.
6. Migration must use the modern preview/commit path and bind the commit to the base revision used for preview.
7. Authorization, audit, secret handling, integrity verification, and persistence remain responsibilities of the modern Configuration pipeline.
8. A failed preflight or failed later validation must leave the active configuration unchanged.
9. The legacy parser must not become a second implementation of Configuration precedence, defaults, Profile semantics, or schema rules.
10. Any change to the accepted legacy grammar must be treated as a compatibility change and accompanied by fixtures, tests, and an explicit decision.

## 10. Testing requirements

The tool should have a focused automated test suite that invokes the public command-line interface in isolated temporary directories. Tests must verify observable exit codes, standard output, standard error, and input-file immutability; testing only private helper functions is insufficient.

### Required positive cases

- Empty file.
- Whitespace-only file.
- Full-line comments using both supported comment markers.
- Leading and trailing whitespace around a key.
- Value containing additional `=` characters.
- Value containing punctuation and URL-like text.
- Several distinct keys.
- Deterministic success summary for a known number of entries.

### Required negative cases

- Missing positional argument.
- More than one positional argument.
- Missing input file.
- Directory supplied instead of a regular file.
- Unreadable input where the test environment can reliably represent that condition.
- Invalid UTF-8.
- Non-comment line without a delimiter.
- Empty key before the delimiter.
- Duplicate key on adjacent lines.
- Duplicate key separated by comments and blank lines.
- Duplicate key with surrounding whitespace.
- Case-distinct keys, to lock down case-sensitive behavior.
- A malformed later line, proving no success is emitted after an earlier valid line.
- Very large input and many duplicate records, with bounded and deterministic behavior.

### Integration and regression cases

- Run against each of the four checked-in legacy fixtures.
- Verify that preflight success is not treated as schema-validation success.
- Verify that unknown keys and invalid typed values are rejected by the modern migration validator, not accepted by this script.
- Verify that a failed preflight/validation does not mutate the active Configuration revision or persisted data.
- Verify that the command remains callable from the repository's supported build/test environment without relying on the caller's current directory.
- Verify that diagnostics do not disclose values when a fixture contains a sentinel secret string.
- Verify the documented exit and output contract across supported Python versions.

Tests must use temporary files and must not modify the checked-in fixtures. Any new test source or test registration must be classified in the Configuration test inventory and connected to the repository's actual test/build entry point. A test file that is not executed is not evidence of coverage.

## 11. Maintenance and compatibility policy

- Keep the script standard-library-only unless a concrete, reviewed requirement justifies a dependency.
- Keep parsing behavior explicit and small; avoid permissive fallback parsing.
- Do not broaden the format by accident through generic parser libraries.
- Preserve compatibility with existing fixtures unless a deliberate migration decision authorizes a breaking change.
- When grammar changes, update this contract, fixtures, tests, and the relevant Configuration decision together.
- Keep documentation synchronized with the actual CLI, diagnostics, and registered tests.
- Do not claim test execution, Python-version coverage, or integration coverage unless the corresponding command was actually run and its result recorded.

## 12. Acceptance criteria

The tool is ready for its intended role only when:

- The grammar is explicit, deterministic, and covered by CLI-level tests.
- Valid input produces exit status zero and no side effects.
- Invalid input produces a useful, value-safe diagnostic and non-zero status.
- Input and filesystem failures are handled predictably.
- Duplicate handling and delimiter behavior are unambiguous.
- The tool never performs schema validation or migration implicitly.
- The host always continues through closed-schema validation and the modern preview/commit pipeline.
- The four historical fixtures remain clearly classified as compatibility inputs.
- Build/test integration executes the tests that claim to cover this tool.
- Documentation and implementation agree, and all claims about verified behavior are supported by actual test results.

## 13. Relationship to adjacent documentation

- `../README.md` defines the Configuration product vision and system-wide responsibilities.
- `../Documentation/TECHNICAL_CONTRACTS.md` records implementation contracts and evidence-backed status.
- `../Documentation/DECISIONS.md` records accepted scope and compatibility decisions, including the status of legacy `.cfg` fixtures.
- `../Tests/TEST_MATRIX.md` is the authoritative inventory for Configuration test sources and their active/archived classification.

This README is specific to the legacy key/value preflight utility. It does not supersede those system-level contracts.
