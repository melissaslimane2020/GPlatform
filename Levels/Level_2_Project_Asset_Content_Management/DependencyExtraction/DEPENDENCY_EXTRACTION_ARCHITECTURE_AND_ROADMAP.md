# GPlatform Dependency Extraction
## Official Architecture Assessment, Gap Analysis & Professional Roadmap

**Document type:** Engineering architecture specification and implementation roadmap  
**System:** `DependencyExtraction`  
**Level:** `Level_2_Project_Asset_Content_Management`  
**Canonical owner:** `Levels/Level_2_Project_Asset_Content_Management/DependencyExtraction/`  
**Repository:** `melissaslimane2020/GPlatform`  
**Baseline reviewed:** `main`, 2026-12-16  
**Status:** Architecture assessment; recommendations below are target requirements, not claims that they are already implemented.

## 0. Implementation delta after the baseline review (2026-12-17)

The following concrete implementation changes have since been committed to `main`. This section supersedes baseline statements below only where explicitly stated.

- Added `DependencyAnalysisRequest`, `DependencyAnalysisResult` (schema version 1), explicit root asset IDs, structured diagnostic codes, provenance-bearing edges, deterministic result ordering, and measured traversal metrics.
- Replaced recursive resolution with iterative depth-first traversal. Asset IDs, canonical on-disk paths, duplicate canonical paths, root IDs, project-root containment, cycles, and configurable asset/edge/depth/per-asset-reference/total-reference/time budgets are checked.
- Analysis graph publication is transactional. Failed or cancelled analysis returns no graph/edge/reachable-asset projection. The legacy `Resolve` adapter also commits to its caller graph only after success and retains its old scene/timeline key convention solely for compatibility.
- Cancellation now flows through the legacy callback adapter into the stop-token parser contract. Extractor reference output is transactional.
- glTF parsing now uses nlohmann-json, added as a vcpkg dependency. glTF 2.0 asset metadata and relevant buffers/images structure are checked. GLB validates the header, declared length, chunk boundaries/alignment, JSON-first ordering, optional single BIN chunk, and rejects unsupported/duplicate/out-of-order chunks.
- Registered asset paths are checked against the canonical project root and must resolve to regular files. Duplicate canonical paths are rejected. Reference URI decoding rejects malformed escapes, encoded separators, controls, rooted/drive-qualified paths, network references, and canonical escapes.
- Unknown, Audio, Video, and NativeMesh formats are no longer silently treated as dependency-free. Texture alone retains an explicit no-nested-reference extractor under the current contract.
- Moved the executable test target and CTest registration into this module's own CMakeLists. Added tests for explicit roots, provenance, duplicate paths, unsupported formats, cycles, transactional failure, malformed JSON/GLB, unsafe URIs, valid GLB, and cancellation.

**Verification limitation:** these source changes and test registrations have not been compiled or executed on Windows in this change. They are implemented in source but remain build/runtime unverified. The glTF parser validates the dependency-relevant subset described in the module support matrix, not the complete Khronos glTF schema. OBJ, MTL, FBX, and shader support remain partial. Cache, parallelism, incremental analysis, audit mode, full schema validation, fuzzing, and benchmark baselines remain unimplemented.


---

## 1. Executive definition

Dependency Extraction is the authoritative service that discovers, validates, resolves, and reports the file-to-file dependencies required by a project asset and its transitive dependencies.

Its job is to answer, reliably and reproducibly:

- Which files does a selected root asset require?
- Which nested files do those files require?
- Which references are missing, invalid, external, unsafe, duplicated, or cyclic?
- Which exact project-relative files must be included by a downstream consumer?
- Why is each dependency included, and which source asset/reference introduced it?

The system is a foundational project-content capability. It is not a package exporter, cooker, asset registry, project browser, or generic graph library. Those systems may consume its public contract, but must not duplicate its format parsers or resolution rules.

**Architectural objective:** evolve the current format-aware recursive resolver into a deterministic, secure, extensible, diagnosable, testable dependency-analysis subsystem suitable for large projects and production asset pipelines.

## 2. Ownership and boundaries (mandatory)

### 2.1 Sole implementation

All dependency-extraction implementation, format parsers, resolution logic, public contracts, tests, fixtures, and module documentation belong under this directory.

No second authoritative implementation may be introduced in ProjectManagement, ProjectExportService, GamePackagingAndCooker, AssetImportPipeline, or any other level.

### 2.2 Responsibilities

**This module owns:**

- Extractor registration and format dispatch.
- Format-specific reference discovery.
- Reference decoding and normalization.
- Project-root containment and path safety checks.
- Asset identity/path matching for dependency resolution.
- Recursive/transitive traversal and cycle detection.
- Missing-dependency and malformed-reference diagnostics.
- Cancellation, resource limits, and deterministic result production.
- Dependency provenance and machine-readable analysis results.
- The public API, module tests, fixtures, and compatibility contract.

**Consumers own:**

- Selecting project/scene/timeline roots and supplying root asset identities.
- Deciding what to package, export, cook, copy, or omit.
- Applying packaging policy, compression, signing, and output layout.
- User-facing workflow and presentation.
- Consuming the dependency result through this module's public API.

### 2.3 Adjacent systems

- `AssetRegistry` owns asset records, GUIDs, and asset-type metadata. DependencyExtraction consumes its public data contract; it must not become a second registry.
- Level 1 `DependencyGraph` is a general-purpose graph facility. It is not a second asset dependency extractor. Reuse its contract only if doing so does not create an ownership inversion or duplicate domain semantics.
- `ProjectManagement` and `GamePackagingAndCooker` are consumers. They must not parse glTF, OBJ, MTL, FBX, or shader includes themselves.
- Level 2 systems may depend on same-level systems only through documented public contracts and an acyclic dependency structure. No lower level may depend upward on Level 2.

## 3. Existing implementation — verified baseline

The following observations come from the inspected `README.md`, module `CMakeLists.txt`, public headers, implementation files, and the visible runtime CMake integration on `main`.

### 3.1 Files and integration observed

| File | Observed responsibility |
|---|---|
| `CMakeLists.txt` | Builds static target `GPlatformDependencyExtraction`; adds public include paths; requires C++20 and Assimp. |
| `include/GPlatform/Project/DependencyExtractorRegistry.hpp` | Declares `AssetDependencyReference`, extractor callback contract, registration and dispatch API. |
| `include/GPlatform/Project/DependencyExtractionService.hpp` | Declares `DependencyExtractionService::Resolve`, cancellation callback, and map/set dependency graph type. |
| `src/DependencyExtractorRegistry.cpp` | Implements format dispatch and current glTF/GLB, OBJ, MTL, shader, and FBX extractors. |
| `src/DependencyExtractionService.cpp` | Builds asset lookup maps, traverses dependencies recursively, detects cycles, and reports missing GUIDs/references. |
| `README.md` | Documents module ownership, current format coverage, safety intent, and runtime integration. |

The module is added as a subdirectory from `src/CMakeLists.txt`. The runtime currently compiles the module as a distinct target. The inspected module CMake links Assimp and declares the module target; its visible target definition does not itself show a module-owned test target.

### 3.2 Current functional capabilities

| Capability | Baseline observation | Assessment |
|---|---|---|
| Extractor registry | Registration by `AssetType`; duplicate type registration is rejected. | Implemented basic registry. |
| glTF JSON | Scans JSON string tokens for `uri` values. | Partial parser; requires replacement with a standards-compliant parser. |
| GLB | Checks GLB magic/version/declared length and reads a JSON chunk. | Partial container validation; additional chunk validation required. |
| OBJ | Reads `mtllib` directives. | Basic support; path/grammar edge cases remain. |
| MTL | Recognizes a set of texture-map directives. | Basic support; option parsing and format coverage remain incomplete. |
| Shader source | Reads quoted local `#include` references and ignores angle-bracket system includes. | Basic support; preprocessor semantics and conditional includes are incomplete. |
| FBX | Uses Assimp material texture references and validates embedded texture indices. | Useful initial coverage; dependency behavior and embedded/external cases need broader tests. |
| Other asset types | Texture, audio, native mesh, video, and unknown currently use a no-dependency extractor. | Explicitly unsupported for nested references unless their format contract guarantees none. |
| Recursive resolution | Resolves references recursively against registry records. | Implemented basic traversal. |
| Cycle detection | Uses Unvisited/Visiting/Visited traversal states. | Implemented for traversed paths. |
| Missing dependencies | Reports references that cannot be matched to registered asset paths. | Implemented basic failure path. |
| GUID validation | Rejects empty and duplicate asset IDs; detects missing IDs encountered during traversal. | Partial validation. |
| Path safety | Rejects absolute/rooted paths, network URLs, malformed percent encoding, and paths that resolve outside the project root. | Important baseline; hardening still required. |
| Cancellation | Checks cancellation during recursive asset traversal. | Coarse-grained; does not interrupt long parser operations. |
| Determinism | Uses ordered map/set for graph output. | Partial; normalization, diagnostics, parser order, and stable serialization need a formal contract. |
| Diagnostics | Returns a boolean and one error string. | Insufficient for production tooling and batch validation. |
| Caching/concurrency | No cache or parallel extraction is visible in the inspected service. | Not present in the inspected implementation. |

### 3.3 Current API shape

The current public service exposes a synchronous operation conceptually equivalent to:

```cpp
bool Resolve(
    const std::filesystem::path& projectRoot,
    const std::vector<AssetRecord>& assets,
    DependencyGraph& graph,
    const CancellationCheck& cancelled,
    std::string& error
) const;
```

The registry accepts an `AssetType`, project root, asset path, output reference vector, and error string. An extracted reference currently carries a project-relative path and its source spelling.

This is a workable prototype contract, but it couples input roots, mutable graph state, cancellation, and diagnostics too tightly for a mature public API.

## 4. Critical gaps and risks to close

The following are engineering findings or risks visible from the inspected implementation. They are not claims that every failure has already occurred in production.

### P0 — Correctness and security

1. **Replace the hand-written glTF JSON scanner.** The current scanner is not a complete JSON parser. It does not implement full JSON escape/unicode semantics and can mis-handle valid but unusual JSON. Parse a standards-compliant JSON document, validate the glTF schema fields relevant to dependencies, and reject malformed structures deterministically.
2. **Complete GLB container validation.** Validate header, version, total length, chunk boundaries, chunk ordering, JSON chunk rules, optional BIN chunk rules, duplicate/unknown chunks, integer overflow, and truncation. Enforce configured maximum file/chunk sizes before allocation.
3. **Make path validation a single security boundary.** Validate the asset's own registered path as well as every extracted reference. Reject rooted paths, drive/UNC paths, traversal, alternate separators, invalid encodings, device paths, and paths escaping through symlinks/reparse points. Define case-sensitivity and Unicode normalization policy per supported platform.
4. **Protect against filesystem races.** Canonicalize-and-check followed by later open can be vulnerable to time-of-check/time-of-use changes. Where supported, use root-relative secure file opening and revalidate the opened object; document platform-specific limitations.
5. **Do not silently treat unsupported formats as dependency-free.** A no-op extractor must mean “format contract confirms no external references,” not “we have not implemented this parser.” Return an explicit status such as `UnsupportedFormat` or `CoverageUnknown` for formats that may contain references.
6. **Make resolution transactional.** Build into a local result and publish it only on success. The current service mutates the caller's graph during traversal, so a failed resolution can leave partial edges behind.
7. **Detect duplicate normalized asset paths.** The current path map uses `emplace` without checking whether a second asset occupies the same normalized path. Reject ambiguous registry input with a diagnostic.
8. **Validate root inputs explicitly.** The current service discovers roots by scanning graph entries whose keys start with `scene:` or `timeline:`. Replace magic string prefixes with typed root descriptors or an explicit root-ID list and validate every root before traversal.
9. **Bound recursion and resource consumption.** Deep or adversarial dependency chains can exhaust the call stack or consume excessive memory/CPU. Use iterative traversal and configurable limits for assets, edges, depth, file bytes, references per file, and total analysis time.
10. **Fix URI decoding policy.** Define handling for malformed percent escapes, encoded separators, NUL/control characters, fragments/query strings, UTF-8 validity, and repeated decoding. Decode exactly once and never permit decoded traversal to bypass containment checks.

### P1 — Format fidelity and diagnosability

11. **glTF/GLB:** cover buffers, images, extension-defined external resources, URI data payloads, URI fragments, and extension policy. Distinguish embedded buffer data from external files. Test JSON and binary containers independently.
12. **OBJ/MTL:** parse comments, whitespace, quoted paths, multiple material libraries, map options, escaped spaces, and platform path conventions. MTL texture map options must not be mistaken for the filename.
13. **Shader includes:** support the documented preprocessor grammar, nested includes, include search roots, conditional compilation policy, macro-expanded includes if supported, cycle reporting, and system/vendor include classification. Clearly state whether discovery is lexical or compiler-equivalent.
14. **FBX:** test ASCII and binary FBX, external texture paths, embedded media, duplicate material slots, malformed embedded indices, and Assimp version behavior. Verify that the chosen Assimp import flags preserve the references needed for analysis.
15. **Structured diagnostics:** replace a single error string as the only output with severity, stable error code, asset GUID, owner path, source reference, resolved path, parser/format, and actionable message. Preserve a human-readable summary for simple callers.
16. **Provenance:** record why each edge exists: owner asset, raw source token, normalized target, extractor/format, and source location when available.
17. **Cancellation:** check cancellation while reading and parsing large files and between reference batches, not only between recursive assets.
18. **Deterministic behavior:** define stable ordering for assets, edges, diagnostics, and serialized reports. Same project snapshot and same options must produce byte-stable output where applicable.
19. **Registry identity:** define path comparison, case handling, Unicode normalization, duplicate GUID/path policy, and behavior when an extracted file is not indexed in AssetRegistry.
20. **Failure policy:** define strict mode (any unresolved required reference fails) and audit mode (returns a complete report with unresolved items) without silently weakening package safety.

### P2 — Scale, maintainability, and integration

21. **Inject a reusable extractor registry.** Avoid constructing a fixed registry inside every Resolve call. Support controlled registration, immutable snapshots, and explicit format capabilities.
22. **Add safe caching.** Cache parsed references using content hash or a robust file identity plus extractor/version/options fingerprint. Invalidate on file changes, registry changes, parser version changes, or policy changes.
23. **Add bounded parallel extraction.** Parallelize independent file parsing only after parser thread-safety and deterministic merge rules are established. Keep traversal/result publication deterministic.
24. **Expose progress and cancellation tokens.** Report completed/total assets, current asset, references found, and stage; callbacks must not compromise thread safety.
25. **Add incremental analysis.** Recompute only changed assets and their affected dependency closure, while guaranteeing correctness after rename/delete/type changes.
26. **Add graph queries.** Provide direct dependencies, transitive closure, reverse dependencies/impact analysis, orphan detection, and dependency path explanation.
27. **Add export-facing projections.** Offer a stable dependency manifest/result view; do not move packaging policy into this module.
28. **Improve portability.** Remove unnecessary Windows-only assumptions from path parsing and tests. Keep the module's public contract portable even if the current application build is Windows-focused.
29. **Define ABI/API compatibility.** Version public result schemas and document source/binary compatibility expectations for consumers.
30. **Observe performance.** Instrument parse time, resolution time, cache hits, bytes read, graph size, and error counts without leaking sensitive local paths into telemetry.

## 5. Target architecture

Use a pipeline with explicit stages and immutable stage outputs:

```text
RootSelection
    |
    v
InputSnapshot + RegistryValidation
    |
    v
FormatDetection + ExtractorRegistry
    |
    v
Format Parsers -> RawReference Records
    |
    v
Reference Normalization + Security Policy
    |
    v
Asset Identity / Path Resolution
    |
    v
Iterative Graph Traversal + Cycle Analysis
    |
    v
Validation + Provenance + Diagnostics
    |
    v
Immutable DependencyAnalysisResult
    |
    +--> Project Packaging / Cooker
    +--> Project Export consumers
    +--> Dependency audit / editor diagnostics
```

### 5.1 Recommended internal components

- **DependencyAnalysisService:** orchestrates a complete analysis request and guarantees transactional result publication.
- **ExtractorRegistry:** owns extractor descriptors, supported formats/extensions, parser version, capability flags, and registration policy.
- **FormatDetector:** maps file identity/content signature to a format; extension alone must not be trusted for container formats.
- **IGeneric/Format Extractor contract:** converts one asset into raw dependency references and parse diagnostics without deciding packaging policy.
- **ReferenceNormalizer:** performs decoding, separator normalization, URI classification, and canonical project-relative representation.
- **DependencyPathPolicy:** owns project-root containment, symlink/reparse policy, allowed schemes, and absolute-path rejection.
- **AssetIndexSnapshot:** immutable GUID/path/type lookup built from AssetRegistry input with duplicate validation.
- **DependencyResolver:** performs iterative traversal and maps references to asset identities.
- **CycleAnalyzer:** reports cycle paths and strongly connected components where useful; do not conflate cycles with shared dependencies.
- **DependencyDiagnostics:** stable codes, severity, provenance, and localization-ready message parameters.
- **DependencyCache:** optional content-addressed parse cache with explicit invalidation.
- **DependencyReportSerializer:** stable machine-readable output for diagnostics/reproducibility; serialization format must be versioned.
- **DependencyMetrics:** optional counters/timers, with no mandatory telemetry dependency.

### 5.2 Recommended public API direction

Do not break existing consumers in one step. Introduce a versioned request/result API and keep the current `Resolve` as a compatibility adapter until all callers migrate.

Illustrative target contract (design example, not an existing implementation):

```cpp
struct DependencyAnalysisRequest {
    std::filesystem::path projectRoot;
    std::vector<AssetRecord> assets;
    std::vector<std::string> rootAssetIds;
    DependencyAnalysisOptions options;
    CancellationToken cancellation;
};

struct DependencyDiagnostic {
    DiagnosticSeverity severity;
    DependencyErrorCode code;
    std::string assetId;
    std::filesystem::path ownerPath;
    std::string sourceReference;
    std::filesystem::path resolvedPath;
    std::string message;
};

struct DependencyEdge {
    std::string fromAssetId;
    std::string toAssetId;
    DependencyProvenance provenance;
};

struct DependencyAnalysisResult {
    AnalysisStatus status;
    std::vector<DependencyEdge> edges;
    std::vector<std::string> reachableAssetIds;
    std::vector<DependencyDiagnostic> diagnostics;
    DependencyAnalysisMetrics metrics;
    std::uint32_t schemaVersion;
};
```

The real API should use GPlatform's existing cancellation, diagnostics, path, and result conventions where they exist. Do not introduce duplicate foundational abstractions.

### 5.3 Result semantics

- A successful strict analysis has no unresolved required dependencies and satisfies all configured security policies.
- A report-only analysis may complete with diagnostics, but must not be mistaken for a package-safe result.
- Cancellation is a distinct terminal status, not a generic parse failure.
- Unsupported format coverage is explicit and visible to callers.
- A failed or cancelled request never publishes a partially mutated result as if it were complete.
- Every edge must be traceable to at least one source reference; multiple references to the same target may be retained as provenance even if the graph projection deduplicates the edge.

## 6. Recommended module file structure

Keep the module self-contained. Introduce files incrementally; do not create empty placeholders or duplicate public APIs.

```text
DependencyExtraction/
├── CMakeLists.txt
├── README.md
├── DEPENDENCY_EXTRACTION_ARCHITECTURE_AND_ROADMAP.md
├── include/
│   └── GPlatform/Project/DependencyExtraction/
│       ├── DependencyAnalysisService.hpp
│       ├── DependencyAnalysisRequest.hpp
│       ├── DependencyAnalysisResult.hpp
│       ├── DependencyAnalysisOptions.hpp
│       ├── DependencyDiagnostic.hpp
│       ├── DependencyEdge.hpp
│       ├── DependencyExtractor.hpp
│       ├── DependencyExtractorRegistry.hpp
│       ├── DependencyReference.hpp
│       ├── DependencyPathPolicy.hpp
│       ├── DependencyCache.hpp
│       └── DependencyReport.hpp
├── src/
│   ├── DependencyAnalysisService.cpp
│   ├── DependencyExtractorRegistry.cpp
│   ├── DependencyResolver.cpp
│   ├── DependencyPathPolicy.cpp
│   ├── DependencyReferenceNormalizer.cpp
│   ├── DependencyDiagnostics.cpp
│   ├── DependencyCache.cpp
│   ├── DependencyReportSerializer.cpp
│   └── Extractors/
│       ├── GltfDependencyExtractor.cpp
│       ├── GlbDependencyExtractor.cpp
│       ├── ObjDependencyExtractor.cpp
│       ├── MtlDependencyExtractor.cpp
│       ├── FbxDependencyExtractor.cpp
│       └── ShaderIncludeExtractor.cpp
├── tests/
│   ├── CMakeLists.txt
│   ├── Unit/
│   ├── Format/
│   ├── Security/
│   ├── Integration/
│   ├── Regression/
│   └── Fixtures/
└── docs/
    ├── FORMAT_SUPPORT_MATRIX.md
    ├── SECURITY_MODEL.md
    ├── API_CONTRACT.md
    └── PERFORMANCE_AND_LIMITS.md
```

**Important:** this is a target layout, not a claim that all listed files currently exist. Reuse or rename existing files where practical; do not retain duplicate implementations during migration. Public headers should remain in the established `GPlatform/Project` include namespace unless a coordinated consumer migration justifies a change.

## 7. Format support policy and expansion plan

Maintain a versioned support matrix. Each format must state whether discovery is complete, partial, unsupported, or intentionally reference-free.

| Format/family | Current observed coverage | Target requirements |
|---|---|---|
| glTF 2.0 JSON | Partial URI scan | Standards-compliant JSON parsing, buffers/images/extensions, URI semantics, schema validation. |
| GLB 2.0 | Partial header + JSON chunk | Full chunk validation, embedded BIN handling, external resources, malformed-container tests. |
| OBJ | Basic `mtllib` | Complete supported grammar, quoted/multi-file paths, robust whitespace/comment handling. |
| MTL | Common texture directives | Full supported map-option grammar and filename extraction. |
| FBX | Assimp material textures | ASCII/binary, embedded/external media, version coverage and regression fixtures. |
| Shader includes | Basic quoted include | Documented preprocessor model, nested includes, conditional/include-root policy. |
| USD / USDA / USDC | Not observed | Add only with a selected parser/library and explicit package semantics. |
| Material graphs (engine-native) | Not observed | Parse texture/subgraph references from the authoritative material schema. |
| Scene/prefab formats | Root references supplied by consumers; parser not observed here | Add only if those files themselves own serialized asset references. |
| Audio/video containers | No-op registration currently | Determine whether project sidecars, playlists, subtitles, proxies, or external streams are package dependencies. |
| Fonts/localization/data files | No-op or unverified | Add parsers only where format semantics contain external references. |

Do not claim universal support for a format based only on extension recognition. Publish a per-format coverage level and tested version range.

## 8. Security model

Dependency references are untrusted input. Treat project files, imported assets, archive contents, and third-party model files as potentially malicious.

Required controls:

- Project-root sandboxing with canonical and opened-file identity checks.
- Explicit URI scheme allowlist; no network fetching in the extraction service.
- Reject absolute paths, UNC/device paths, drive-qualified paths, traversal, NUL/control bytes, and invalid encodings.
- Decode percent escapes exactly once; reject malformed sequences and encoded path tricks.
- Explicit symlink/reparse-point policy; prevent escape outside project root.
- File size, chunk size, reference count, graph size, traversal depth, and time limits.
- Parser memory/CPU limits where feasible; isolate high-risk third-party parsers when warranted.
- Safe handling of malformed/truncated files and integer overflow.
- No automatic execution of scripts, shader compilers, plugins, or external tools during extraction.
- Avoid logging secrets or full machine-specific absolute paths by default.
- Fuzz all parsers and path normalization boundaries.
- Security regression tests for every previously fixed vulnerability.

## 9. Testing and quality strategy

A production-grade module needs its own independently runnable test target and fixtures. Tests must run as ordinary user/developer initiated builds; this document does not authorize automation or workflow execution.

### 9.1 Unit tests

- Registry registration, duplicate rejection, missing extractor, empty callback.
- Reference normalization, URI decoding, separators, Unicode, case policy.
- Asset index duplicate GUID/path and invalid root checks.
- Iterative traversal, shared dependencies, disconnected assets, cycles, deep graphs.
- Transactional output behavior on error/cancellation.
- Stable ordering and diagnostic codes.

### 9.2 Format tests

- Valid minimal and complex files for every supported format.
- Multiple references to one target.
- Nested references and mixed relative directories.
- Embedded versus external resources.
- Escaped/quoted paths and Unicode filenames.
- Unsupported extensions and misleading extensions.
- Malformed, truncated, oversized, and adversarial fixtures.

### 9.3 Security tests

- `../` traversal and encoded traversal.
- Absolute, drive, UNC, device, and network paths.
- Symlink/reparse escape and path replacement race scenarios.
- NUL/control characters and invalid UTF-8.
- Malformed percent encodings and double-encoding.
- GLB length/chunk integer overflow and oversized payloads.
- Deep dependency chains, huge fan-out, repeated references, parser denial-of-service inputs.

### 9.4 Integration tests

- AssetRegistry snapshot -> DependencyExtraction -> immutable result.
- Scene and Timeline root selection supplied by their owning consumers.
- DependencyExtraction result consumed by GamePackagingAndCooker without duplicate parsing.
- Missing/unsupported dependency blocks strict package validation.
- Incremental re-analysis after add, modify, rename, delete, and asset-type change.
- Compatibility tests for all existing callers of `Resolve`.

### 9.5 Fuzzing and regression

- Fuzz JSON/glTF, GLB chunk parser, OBJ, MTL, shader include parser, and path normalizer.
- Preserve every crash or security issue as a deterministic regression fixture.
- Run sanitizers where supported by the project's toolchain.
- Use property tests for normalization and deterministic graph output.

### 9.6 Quality gates

- No warnings introduced under the repository's supported warning profile.
- No silent unsupported-format success.
- No partial result on failed/cancelled strict analysis.
- Deterministic result for identical snapshot/options.
- All public API behavior documented.
- Test coverage includes success, failure, malformed input, security boundaries, and cancellation.
- Performance budgets are measured against representative large projects and recorded, not guessed.

## 10. Performance and scalability targets

Do not hard-code arbitrary performance claims before measuring representative GPlatform projects. Establish benchmark datasets and record baselines first.

Measure at least:

- Number of registered assets, visited assets, unique edges, and duplicate references.
- Total bytes read and largest input file.
- Per-format parse latency and total analysis latency.
- Peak memory, traversal frontier size, and diagnostic count.
- Cache hit/miss rates and invalidation correctness.
- Cancellation response latency.
- Incremental analysis work compared with full analysis.

Recommended design principles:

- Parse each unchanged asset at most once per valid cache key.
- Use iterative graph traversal.
- Reuse immutable asset-index snapshots.
- Apply bounded concurrency with deterministic result merging.
- Stream or cap large files rather than reading arbitrary files without limits.
- Avoid repeated full-path canonicalization when a validated snapshot can safely be reused.
- Keep profiling optional and low-overhead in production.

## 11. Consumer integration contract

Consumers must pass explicit root asset IDs and a stable AssetRegistry snapshot. They must not encode root semantics using string prefixes such as `scene:` or `timeline:` in the long-term API.

The module returns dependency facts and diagnostics. Consumers decide policy:

- **GamePackagingAndCooker:** use strict mode before packaging; package only validated reachable assets and apply its own cooking/layout policy.
- **Project export consumers:** request the dependency closure for export roots; do not parse asset formats themselves.
- **ProjectManagement:** provide project context and root references through public contracts; do not own extraction.
- **Editor/audit tools:** display provenance and diagnostics, including unsupported-format coverage.

All consumers must treat `UnsupportedFormat`, `MissingDependency`, `UnsafeReference`, `CycleDetected`, `Cancelled`, and `InternalError` as distinct outcomes where applicable.

## 12. Implementation roadmap

### Phase 0 — Baseline and ownership lock
- Inventory all current references to the public headers and service.
- Confirm all implementation and tests are inside this module.
- Record existing behavior with characterization tests before changing it.
- Confirm no duplicate parser or resolver remains elsewhere.
- Document current format support and exact limitations.

**Exit gate:** ownership map, consumer map, and baseline tests are reviewed.

### Phase 1 — Correctness and security foundation
- Introduce explicit root IDs and validated AssetIndexSnapshot.
- Add duplicate normalized path detection.
- Validate registered asset paths and all references with one path policy.
- Make result publication transactional.
- Replace recursive traversal with iterative traversal and limits.
- Add structured diagnostic codes and distinct statuses.
- Replace hand-written glTF JSON parsing and complete GLB validation.

**Exit gate:** P0 tests pass; no partial result leaks; traversal is bounded.

### Phase 2 — Format parser maturity
- Harden OBJ/MTL grammar.
- Formalize shader include semantics.
- Expand FBX embedded/external tests.
- Add format capability/support metadata and explicit unsupported behavior.
- Add parser fixtures and fuzz targets.

**Exit gate:** every advertised format has documented coverage and regression fixtures.

### Phase 3 — Public API and integration
- Introduce request/result API while preserving a compatibility adapter.
- Migrate consumers to explicit root IDs and immutable results.
- Remove any duplicate consumer-side extraction logic.
- Add end-to-end package/export tests.

**Exit gate:** all consumers use the single module API; old API deprecation is documented.

### Phase 4 — Scale and developer experience
- Add content-addressed parse caching with safe invalidation.
- Add bounded parallel parsing and progress reporting.
- Add incremental analysis and reverse dependency queries.
- Add stable report serialization and performance benchmarks.

**Exit gate:** correctness remains identical with cache/concurrency enabled; benchmark results are published.

### Phase 5 — Production hardening
- Complete fuzzing/security regression coverage.
- Establish supported format/version matrix and compatibility policy.
- Add diagnostics documentation and operational limits.
- Verify clean build/test behavior on supported toolchains.
- Review API/ABI stability and ownership boundaries.

**Exit gate:** all release acceptance criteria below are satisfied and evidence is recorded.

## 13. Release acceptance checklist

A release must not be described as complete until the applicable items are evidenced:

- [ ] One authoritative implementation exists only in this module.
- [ ] Public API and consumer contracts are documented and versioned.
- [ ] Root assets are explicit and validated.
- [ ] All asset GUIDs and normalized paths are unique and validated.
- [ ] Format support is explicit; unsupported formats never masquerade as complete.
- [ ] glTF JSON and GLB parsing are standards-compliant and bounded.
- [ ] OBJ, MTL, FBX, and shader coverage is tested against documented grammar/version ranges.
- [ ] Path and URI security policies are centralized and adversarially tested.
- [ ] Symlink/reparse and filesystem race behavior is documented and tested where possible.
- [ ] Traversal is iterative, bounded, deterministic, and cycle-aware.
- [ ] Cancellation is responsive inside long-running stages.
- [ ] Results are immutable/transactional and include provenance.
- [ ] Diagnostics use stable codes and actionable context.
- [ ] Unit, format, integration, security, fuzz, and regression tests exist.
- [ ] Consumers use the public API; no duplicate parser logic remains.
- [ ] Cache and concurrency are optional, bounded, and correctness-preserving.
- [ ] Benchmarks and resource limits are documented.
- [ ] Build/test evidence is recorded truthfully for supported configurations.

## 14. Immediate priority list

The highest-value next engineering steps are:

1. Add/verify a dedicated module test suite and test registration; the inspected module CMake currently shows only the library target.
2. Replace the ad-hoc glTF JSON scanner with a real JSON parser already approved/available in the repository, or add a deliberately selected dependency with clear licensing and build ownership.
3. Complete GLB chunk and length validation.
4. Fix resolver input semantics: explicit root IDs, duplicate path checks, registered-path containment, and transactional output.
5. Replace recursive traversal with an iterative bounded algorithm.
6. Centralize path/URI security and add adversarial tests.
7. Introduce structured diagnostics and explicit unsupported-format status.
8. Document exact OBJ/MTL/FBX/shader coverage and add fixture-based tests.
9. Migrate consumers to the single public API and remove duplicate extraction behavior.
10. Only then prioritize cache, parallelism, incremental analysis, and advanced graph queries.

## 15. Documentation and implementation truth policy

This document describes the target architecture and identifies observed baseline behavior. A proposed file, class, parser, test, feature, or integration must not be reported as implemented until its source exists, is connected to the real execution path, and has appropriate verification evidence.

Use these status labels in future reports:

- **Implemented:** source exists and is connected to the production path.
- **Integrated:** a real consumer invokes the capability through its public contract.
- **Tested:** named tests were actually executed and their result is known.
- **Partial:** some documented cases work; limitations remain.
- **Planned:** design only; no implementation claim.
- **Unverified:** source or integration exists, but build/runtime/test evidence has not been collected.

Never claim a build, test, fuzz run, benchmark, runtime check, or workflow succeeded unless it was actually run and observed.

## 16. References reviewed

- `DependencyExtraction/README.md`
- `DependencyExtraction/CMakeLists.txt`
- `DependencyExtraction/include/GPlatform/Project/DependencyExtractorRegistry.hpp`
- `DependencyExtraction/include/GPlatform/Project/DependencyExtractionService.hpp`
- `DependencyExtraction/src/DependencyExtractorRegistry.cpp`
- `DependencyExtraction/src/DependencyExtractionService.cpp`
- `src/CMakeLists.txt`
- `Levels/Level_2_Project_Asset_Content_Management/README.md`

**Review limitation:** this assessment inspected the files listed above and the visible runtime build integration. It did not execute a build or tests, inspect every repository consumer, enumerate every file in the module, or run format/security fuzzers. Test-file presence and full consumer coverage therefore require a separate repository-wide verification before being marked complete.
