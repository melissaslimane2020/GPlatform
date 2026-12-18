# Dependency Extraction

## Ownership and purpose

This module is the sole authoritative implementation of GPlatform asset dependency discovery and transitive resolution. It owns format dispatch, format parsing, URI/path validation, registry-to-file matching, traversal, cycle detection, diagnostics, provenance, tests, and its public request/result contract.

Consumers supply an explicit set of root asset IDs and an AssetRegistry snapshot (or compatible record vector). They decide whether to package, export, cook, copy, or omit the returned reachable assets. This module does not implement packaging policy.

## Implemented execution path

The production target is `GPlatformDependencyExtraction`. Its public entry point is:

- `DependencyExtractionService::Analyze(const DependencyAnalysisRequest&)`: explicit root IDs, configurable resource budgets, stop-token cancellation, structured diagnostics, provenance-bearing edges, stable sorted result projections, and transactional result publication.
- `DependencyExtractionService::Resolve(...)`: compatibility adapter for existing callers. It reads legacy `scene:` / `timeline:` root entries, delegates to `Analyze`, and merges graph edges only after a complete successful result. New consumers must use explicit root IDs.
- `DependencyExtractorRegistry`: format dispatch and secure extractor callbacks. Extractor output is committed only on success. Cancellation is forwarded into parsers that support interruption.

`AssetCooking/ProjectExportService` is migrated to this explicit API: it captures one immutable `AssetRegistrySnapshot`, supplies scene/timeline-selected root asset IDs, forwards its worker stop token, and consumes the returned graph. The legacy `Resolve` adapter remains for compatibility tests/callers, not for the current project-export path.

The resolver uses iterative depth-first traversal. It validates every registered asset ID and on-disk path before traversal, rejects duplicate IDs and canonical paths, enforces project-root containment after symlink resolution, detects cycles, bounds assets/edges/references/depth/time, and never exposes a partial graph after failure or cancellation.

## Current format support

| Asset type / format | Status | Actual behavior |
|---|---|---|
| Model / glTF 2.0 JSON | Partial, bounded | nlohmann JSON parsing, glTF 2.0 asset metadata and buffer/image structure checks, URI discovery including nested extension objects, data URI exclusion, secure local-path resolution. |
| Model / GLB 2.0 | Partial, bounded | Header/version/total-length checks, aligned chunk boundaries, JSON-first ordering, one optional BIN chunk, duplicate/out-of-order/unknown chunk rejection, shared glTF JSON validation. |
| Model / OBJ | Partial | Discovers `mtllib` references with quoted names, multiple whitespace-separated names, and `#` comment handling. Full OBJ grammar, line continuation, and escaped-space behavior are not claimed. |
| Material / MTL | Partial | Discovers common texture-map directives, handles common leading map options, quoted filenames, and `#` comments. Complete option arity and every MTL extension are not claimed. |
| Model / FBX | Partial | Uses Assimp with a project-root-pinned IO handler; collects external material texture references and validates embedded texture indices. The registry accepts `.fbx` through Assimp and handles `.obj`, `.gltf`, and `.glb` with dedicated extractors. |
| Shader | Partial | Discovers quoted local `#include` references, ignores angle-bracket system includes, and strips trailing `//` comments. Macro-expanded includes and block-comment/preprocessor semantics remain unsupported; this is lexical discovery, not compiler-equivalent preprocessing. |
| Texture | Intentionally reference-free | A standalone texture record has no nested project-file references in the current contract. |
| Audio, Video, NativeMesh, Unknown | Unsupported | No extractor is registered. Analysis fails with `UnsupportedFormat`; these types are never reported as dependency-free by default. |

No network resources are fetched. Data URIs are treated as embedded content and do not become project-file edges.

The registry validates the filename extension against the declared `AssetType` before parsing or returning a dependency-free result. The supported extension sets match `AssetRegistry::DetectAssetType`: Model (`.obj`, `.gltf`, `.glb`, `.fbx`), Material (`.mtl`), Shader (`.hlsl`, `.hlsli`, `.fx`), and Texture (`.png`, `.jpg`, `.jpeg`, `.bmp`, `.tif`, `.tiff`, `.gif`, `.ico`, `.webp`). A mismatch fails closed. Audio, Video, NativeMesh, and Unknown have no built-in extractor and remain unsupported.
Reference normalization rejects rooted/drive/UNC paths, parent traversal, raw alternate separators, malformed or encoded path separators, controls, and canonical targets outside the project root. Percent decoding is performed once and URI fragments are removed before local-file resolution.

## Public result contract

`DependencyAnalysisResult` carries schema version 1, terminal status, a deterministic adjacency graph, sorted reachable asset IDs, sorted provenance-bearing edges, structured diagnostics, and measured traversal metrics. Each edge records the owner asset, resolved target asset, owner project-relative path, and original reference token.

Terminal statuses are `Succeeded`, `Failed`, and `Cancelled`. Diagnostic codes distinguish invalid roots/IDs/paths, duplicate IDs/paths, missing roots/dependencies, unsafe references, unsupported formats, extractor failures, cycles, resource-limit failures, and cancellation.

A successful result means every reachable reference discovered by the currently registered extractors resolved to a unique registered file and all configured limits/security checks passed. It does not imply that an unsupported or partially supported format has complete dependency coverage. Consumers requiring package safety must reject unsupported formats and account for the published support matrix.

## Resource limits

Defaults are configured in `DependencyAnalysisOptions`:

- 100,000 registered assets.
- 500,000 unique graph edges.
- 4,096 traversal levels.
- 100,000 references per asset.
- 1,000,000 references total, including duplicate provenance references.
- 30 seconds total analysis budget.

Secure file reads are capped at 512 MiB per file by the Windows pinned reader. The timeout is enforced during analysis and is propagated to cooperative parsers; third-party parser interruption depends on its cancellation callback behavior.

## Build and tests

The module links Assimp and nlohmann-json through vcpkg. When `GPLATFORM_BUILD_TESTS=ON`, this module owns and registers `GPlatform.DependencyExtraction` from its own CMakeLists.

The suite contains real filesystem fixtures for the compatibility resolver, explicit-root analysis, provenance, duplicate path rejection, unsupported asset types, type/extension mismatches, accepted dependency-free texture formats, duplicate and cross-API registration rejection, cycle detection, transactional failure behavior, malformed JSON/GLB, unsafe URI rejection, and valid GLB parsing.

**Verification status:** test source and CTest registration are present. A Windows build and CTest execution have not been performed in this change, so compilation/runtime status remains unverified.

## Known gaps

- OBJ/MTL parsing is not a complete grammar implementation.
- Shader include handling is lexical and does not model macros, conditional compilation, include roots, or compiler semantics.
- FBX/Assimp coverage needs versioned ASCII/binary fixtures and an explicit tested-format matrix.
- glTF extension semantics are discovered by recursively collecting string-valued `uri` properties, but extension schemas are not validated.
- The resolver currently treats cycles as strict failures; there is no audit/report-only policy.
- The registry is constructed by the service and does not yet expose immutable registration snapshots or concurrent mutation guarantees.
- There is no content cache, bounded parallel extraction, incremental analysis, reverse-dependency API, SCC report, or stable report serializer.
- Windows handle-based reads mitigate path replacement races for files opened by the extractor; full handle-relative traversal and all reparse-point race cases still need dedicated security testing.
- Unicode normalization and full Unicode case-folding policy are not implemented. Windows path keys currently use ASCII case folding.

Do not describe the remaining gaps as implemented until source, integration, and executed tests demonstrate them.
