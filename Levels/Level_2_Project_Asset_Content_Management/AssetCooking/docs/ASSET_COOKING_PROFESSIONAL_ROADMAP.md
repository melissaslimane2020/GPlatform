# AssetCooking — Professional Architecture, Gap Analysis & Roadmap

> **Document type:** Engineering architecture specification and implementation roadmap  
> **System:** `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/`  
> **Repository:** `melissaslimane2020/GPlatform`  
> **Target branch:** `main`  
> **Review baseline:** 2026-12-16  
> **Status:** Architecture proposal based on the files inspected on the baseline above. This document does not claim that proposed features are implemented.

---

## 1. Executive vision

AssetCooking must become GPlatform's production-grade content build, cooking, packaging, verification, and release-preparation system.

Its responsibility is to transform a validated GPlatform project into a deterministic, secure, platform-compatible, optimized, installable and verifiable deliverable. It must do substantially more than copy project files into an archive.

The system should support:

- Desktop targets through platform adapters (initially Windows, then Linux and macOS where the runtime supports them).
- Android as a first-class target, with Android-specific asset formats, packaging constraints, signing integration boundaries and deployment metadata.
- Additional platforms only through explicit platform adapters and their legal SDK/toolchain requirements.
- Development, Test, Profile and Shipping configurations.
- Full and incremental cooking, reproducible builds, content caching, package verification, release reports and future patch/DLC workflows.
- A stable public C++ API, a command-line interface and editor-facing asynchronous job APIs.

**Quality objective:** every advertised operation must be implemented, integrated, observable, cancellable where safe, tested, documented and truthful about its result.

## 2. Current repository baseline — verified inventory

The inspected directory currently contains:

| Existing path | Observed responsibility |
|---|---|
| `include/GPlatform/Project/AssetCooker.hpp` | Public `AssetCooker` API, cook options, progress callback, explicit asset list, package extraction. |
| `src/AssetCooker.cpp` | GPACK archive creation/extraction, manifest loading, path checks, SHA-256 helpers and package format handling. |
| `include/GPlatform/Project/ProjectExportService.hpp` | Export job status/snapshot, dependency records, cancellation, wait and embedded-manifest verification API. |
| `src/ProjectExportService.cpp` | Project validation, scene/Timeline reference collection, dependency resolution, export manifest/report generation, cooking orchestration and integrity checks. |
| `tools/CookerMain.cpp` | `GPlatformCooker cook` and `GPlatformCooker extract` command-line entry point. |
| `CMakeLists.txt` | Adds implementation files to `GPlatformRuntime`, builds `GPlatformCooker`, installs public headers. |
| `README.md` | Ownership, module overview and dependency boundaries. |
| `ARCHITECTURE_FILE_MAP.md` | Current file ownership and integration map. |

### 2.1 Existing capabilities evidenced by the inspected code and interfaces

- Portable-named `.gpack` project package format with a package magic and explicit format version.
- Current package version 3 and legacy version 1 handling in the inspected cooker implementation.
- Package creation and extraction entry points.
- SHA-256 hashing and integrity records/verification paths.
- Embedded export manifest support and sidecar manifest/report paths.
- Explicit asset inclusion based on a resolved dependency list.
- Recursive asset dependency resolution through the separately owned Dependency Extraction API.
- Validation of the project manifest, startup scene and startup Timeline.
- Scene and Timeline serialization checks and asset-reference validation paths.
- Asynchronous export worker, status snapshots, progress reporting, cancellation request and wait/join behavior.
- A standalone CLI with `cook` and `extract` commands.
- CMake integration into the existing runtime target rather than a second runtime library.

These are meaningful foundations. They do not by themselves establish that every target platform, every asset importer, compression, signing, incremental cooking, installation, patching or release distribution is complete.

### 2.2 Confirmed architectural constraints and gaps visible in the inspected files

1. **Windows coupling:** `AssetCooker.cpp` includes Windows APIs and BCrypt. The module CMake links Windows libraries (`ole32`, `windowscodecs`) and the CLI uses `wmain`/Windows-specific compile definitions. This prevents treating the current implementation as a proven cross-platform cooker.
2. **Cooking versus archiving:** the current public API demonstrates project collection, dependency selection and archive generation. A complete platform-specific transformation pipeline for meshes, textures, audio, shaders, fonts, animation and other asset classes is not established by these interfaces.
3. **No dedicated test directory was present in the inspected module listing.** Tests may exist elsewhere, but module-owned test coverage and its registration were not evidenced by that listing.
4. **CLI scope:** the inspected CLI exposes only `cook` and `extract`. It does not yet expose a complete inspect, verify, list, diff, cache, platform, profile, sign or publish command contract.
5. **Job model:** the current service represents one active export worker per service instance. A scalable job scheduler, resource-aware parallel cooking and queue policy are not evidenced by the public API.
6. **Release lifecycle:** install, deploy, launch-smoke-test, patch generation, DLC/chunk delivery and distribution-channel integration are not evidenced by the current public interfaces.
7. **Cryptographic trust:** SHA-256 detects content changes when the expected digest is trusted. It does not authenticate the publisher. A signed manifest/package and trusted-key verification policy are required for publisher authenticity.
8. **Format evolution:** package versioning exists, but a published compatibility policy, migration tooling, forward-compatibility rules and long-term format specification are still needed.
9. **Portability contract:** archive byte order, integer encoding, path normalization, compression identifiers, feature flags and compatibility behavior should be specified independently of compiler/host ABI.
10. **Operational guarantees:** deterministic output, atomic publication, crash recovery, cache invalidation, bounded resource consumption and detailed diagnostics require explicit contracts and tests.

This is a source-level baseline review, not a claim that every unlisted capability is absent from every other repository subsystem.

## 3. Product scope and responsibility boundaries

### 3.1 This module owns

- Export orchestration and build job lifecycle.
- Cook pipeline orchestration and cook profiles.
- Platform cooker adapter contracts and their module-local implementations.
- Asset selection and cooked-output mapping, while consuming the Asset Registry and Dependency Extraction public APIs.
- GPACK format, package writer/reader, package inspection and extraction.
- Compression policy integration and package chunk/index metadata.
- Package manifest, integrity verification, signing/verification integration contracts.
- Incremental cook/cache orchestration.
- Release validation reports and package quality gates.
- CLI and public APIs for the capabilities above.

### 3.2 This module must consume, not duplicate

- Project Management and Project Manifest ownership.
- Asset Registry and asset identity ownership.
- Dependency Extraction implementation and public API.
- Scene serialization and Timeline serialization.
- Lower-level filesystem, hashing/cryptography, compression, threading, logging and platform abstraction services where those services already have canonical owners.

Do not create competing registries, serializers, project databases, cryptographic primitives or platform layers inside this module. If a required lower-level service does not exist, document the contract and propose its canonical owner before introducing a duplicate.

### 3.3 Dependency direction

- Level 2 may depend on Level 2 and lower levels (Level 1), through documented public contracts. Higher levels consume the stable package contracts.
- Lower levels must never depend on this module.
- Same-level dependencies must remain acyclic.
- Higher levels may consume stable packaging APIs, but must not become hidden dependencies of the cooker.
- No parallel authoritative Game Cooker or Project Export implementation may be introduced elsewhere.

## 4. Target end-to-end pipeline

The production pipeline should be an explicit sequence of independently testable stages:

1. **Configure:** resolve project, target platform, architecture, configuration, feature flags, cook profile, output path and toolchain identity.
2. **Preflight:** validate project manifest, required startup content, platform support, tool versions, permissions, disk space and configuration compatibility.
3. **Discover:** enumerate project content and metadata through the canonical Asset Registry.
4. **Resolve dependencies:** build a typed dependency graph from startup scenes, maps, timelines, scripts, materials, models, audio, UI, fonts, shaders, plugins and explicit packaging rules.
5. **Validate graph:** detect missing references, invalid IDs, duplicate identities, cycles where disallowed, unsupported asset types and forbidden editor-only dependencies.
6. **Select content:** include required assets, explicitly included assets and platform-required runtime resources; exclude editor-only, unused and disallowed content with an explainable reason.
7. **Cook assets:** invoke registered asset-type cookers to transform source assets into target-ready runtime representations.
8. **Optimize:** compress, resize, transcode, strip unused data, generate mipmaps/LODs/streaming data and apply platform budgets according to profile.
9. **Cache:** reuse valid outputs based on complete content and toolchain fingerprints.
10. **Stage:** construct an isolated staging tree with a deterministic layout and runtime bootstrap metadata.
11. **Package:** write GPACK or a platform-native delivery container through a format/target adapter.
12. **Manifest:** record package identity, build identity, platform, architecture, configuration, content IDs, paths, sizes, hashes, dependencies, cooker versions and required runtime features.
13. **Sign:** sign the release manifest/package metadata using an approved signing provider; never embed private signing keys in the repository or ordinary build logs.
14. **Verify:** reopen the produced artifact, validate structure, paths, bounds, hashes, signature, manifest consistency and required startup content.
15. **Smoke test:** where a target runner/device is available, install or launch the staged result and perform a minimal startup test. Report unavailable target execution honestly.
16. **Publish result:** atomically publish the final artifact and machine-readable report only after all mandatory gates pass.

Every stage must return structured diagnostics, timing, inputs, outputs, warnings and a stable result code.

## 5. Recommended module architecture

Keep the existing canonical module directory. Evolve it by introducing clear internal components instead of growing two large implementation files indefinitely.

### 5.1 Proposed public headers

The following are proposed contracts, not existing files:

| Proposed path | Responsibility |
|---|---|
| `include/GPlatform/Project/PackagingTypes.hpp` | Shared IDs, enums, result codes, platform/configuration types and diagnostic structures. |
| `include/GPlatform/Project/CookProfile.hpp` | Versioned cook profile, quality presets, platform limits and inclusion/exclusion rules. |
| `include/GPlatform/Project/CookPipeline.hpp` | Pipeline request/result and stage orchestration API. |
| `include/GPlatform/Project/IAssetCooker.hpp` | Asset-type cooker interface and registration contract. |
| `include/GPlatform/Project/IPlatformCooker.hpp` | Platform capability discovery and target-specific cooking contract. |
| `include/GPlatform/Project/PackageReader.hpp` | Read-only package inspection, listing and verified streaming reads. |
| `include/GPlatform/Project/PackageWriter.hpp` | Deterministic package construction and atomic finalization. |
| `include/GPlatform/Project/PackageManifest.hpp` | Versioned package metadata and content records. |
| `include/GPlatform/Project/PackageVerifier.hpp` | Structural, hash, signature and policy verification. |
| `include/GPlatform/Project/CookCache.hpp` | Cache key, lookup, validation, eviction and statistics contracts. |
| `include/GPlatform/Project/BuildReport.hpp` | Machine-readable and human-readable build diagnostics. |
| `include/GPlatform/Project/PackageDiff.hpp` | Future package comparison and patch planning contract. |

Preserve existing public APIs where practical. If a breaking change is unavoidable, provide migration notes, compatibility wrappers where appropriate, and update all consumers in the same controlled change.

### 5.2 Proposed implementation layout

Suggested evolution under the existing `src/` directory:

- `Pipeline/CookPipeline.cpp`
- `Pipeline/CookScheduler.cpp`
- `Pipeline/CookStage.cpp`
- `Dependency/ExportDependencyPlanner.cpp`
- `Cookers/MeshAssetCooker.cpp`
- `Cookers/TextureAssetCooker.cpp`
- `Cookers/AudioAssetCooker.cpp`
- `Cookers/AnimationAssetCooker.cpp`
- `Cookers/MaterialAssetCooker.cpp`
- `Cookers/ShaderAssetCooker.cpp`
- `Platforms/WindowsPlatformCooker.cpp`
- `Platforms/LinuxPlatformCooker.cpp`
- `Platforms/MacOSPlatformCooker.cpp`
- `Platforms/AndroidPlatformCooker.cpp`
- `Package/PackageReader.cpp`
- `Package/PackageWriter.cpp`
- `Package/PackageManifest.cpp`
- `Package/PackageVerifier.cpp`
- `Package/PackageCompression.cpp`
- `Security/PackageSigning.cpp`
- `Cache/CookCache.cpp`
- `Reports/BuildReport.cpp`
- `Reports/Diagnostics.cpp`

Only add a source file when its implementation is genuinely separated and integrated. Avoid empty files, placeholder classes and speculative APIs that are not called by the real pipeline.

### 5.3 Proposed tools

Expand `tools/CookerMain.cpp` into a well-tested CLI, or split command handlers while keeping one canonical executable:

- `cook`: cook and package a project.
- `extract`: safely extract a verified package.
- `inspect`: show package metadata and format version.
- `list`: list entries without extracting.
- `verify`: verify structure, hashes, manifest and signature.
- `validate`: run project preflight and dependency validation without publishing a package.
- `clean-cache`: safely remove eligible cache entries.
- `cache-stats`: report cache usage and hit/miss metrics.
- `diff`: compare package manifests.
- `patch`: future delta-patch generation.
- `help` and `version`: stable CLI documentation and tool identity.

CLI requirements: strict argument parsing, UTF-8 paths, exit-code specification, JSON diagnostics option, quiet/verbose modes, cancellation handling, clear usage output and no success message until the operation has actually completed and verified.

## 6. Platform and asset cooking strategy

### 6.1 Platform adapter contract

A platform adapter should declare:

- Platform and architecture identifiers.
- Supported runtime/package format versions.
- Supported asset formats and compression codecs.
- Texture, audio, shader and memory constraints.
- Required toolchain and SDK versions.
- Platform-specific metadata and signing requirements.
- Unsupported features with actionable diagnostics.
- Capability fingerprint used by the cook cache.

Do not scatter `#ifdef _WIN32` across business logic. Keep OS-specific file, crypto, image codec and process APIs behind platform/service adapters. The common pipeline must compile without Windows headers.

### 6.2 Asset cooker responsibilities

Each cooker must validate source data, produce a runtime-ready representation and emit metadata:

- **Meshes:** validate geometry, index ranges and vertex layouts; optimize vertex/index order; generate or validate LODs; choose index widths; preserve required skinning/morph data; optionally generate meshlets only when the renderer supports them.
- **Textures:** inspect dimensions, format, color space, alpha and mip policy; transcode to target-supported GPU formats; generate mipmaps; support streaming/virtual texture metadata where the runtime supports it; enforce device budgets.
- **Materials:** resolve shader/material dependencies; validate parameter schemas; cook compatible material data and variants.
- **Shaders:** compile per target graphics API/device profile; record compiler identity, defines, reflection and required features; fail clearly on unsupported shader variants.
- **Audio:** validate streams, transcode to supported codecs, generate seek/streaming metadata and preserve channel/sample-rate requirements.
- **Animation and skeletons:** validate rigs, tracks and references; compress animation data within configured error tolerances.
- **Scenes and timelines:** validate serialization and all referenced content; generate runtime-optimized representations only when a compatible runtime reader exists.
- **Fonts/UI/localization:** package required glyphs, fallback fonts, UI resources and localization data.
- **Scripts/plugins:** validate target compatibility and include only allowed runtime modules; never package editor-only tools accidentally.

Every cooker needs deterministic input/output contracts, cancellation checkpoints, bounded memory behavior, diagnostics and golden test assets.

## 7. GPACK format and package integrity

The existing GPACK format should be treated as a versioned public file format, not an implementation detail.

### 7.1 Format specification

Publish a format specification defining:

- Fixed magic and format version.
- Explicit byte order and fixed-width integer encodings.
- Header size, flags and feature compatibility.
- Index/table layout and entry offsets.
- Canonical UTF-8 relative paths and normalization rules.
- Compression method and parameters per entry.
- Compressed and uncompressed sizes.
- Content hash algorithm and digest.
- Manifest location and schema version.
- Optional chunk/streaming metadata.
- Signature block and key identifier.
- Unknown-field and unknown-feature behavior.
- Maximum supported sizes and counts.

Do not serialize raw compiler structs or platform-dependent layouts directly.

### 7.2 Compatibility policy

- Define supported reader/writer version ranges.
- Reject unsupported mandatory features safely.
- Preserve backward-reading support only where tests and migration policy justify it.
- Provide explicit migration/upgrade tooling for old package versions where required.
- Maintain golden package fixtures for every supported format generation.
- Never silently reinterpret an unknown format.

### 7.3 Integrity versus authenticity

- SHA-256 or a stronger approved digest verifies content equality.
- A digital signature authenticates the signed manifest/package metadata against a trusted public key.
- Signing keys must be external to source control and protected by the deployment environment or secure signing service.
- Verification must define trusted key rotation, revocation, algorithm policy and unsigned development-package policy.
- Do not describe a package as trusted merely because its hashes match.

## 8. Compression, streaming, chunks and patches

### 8.1 Compression

Provide a codec abstraction rather than hardcoding one algorithm. Evaluate modern codecs such as Zstandard for general-purpose assets and platform-native texture/audio compression for runtime resources. Codec selection must consider CPU cost, memory, random access, ratio, licensing and platform support.

Store codec ID, parameters and uncompressed size per entry. Enforce decompression output limits and reject malformed streams.

### 8.2 Chunking and streaming

Support optional chunking for large projects and content delivery:

- Stable chunk IDs and content ownership.
- Startup-critical content separated from optional content.
- Per-chunk hashes and verification.
- Runtime-compatible random access/streaming.
- Dependency-aware chunk closure.
- Install priority and optional content groups.
- Avoid splitting an asset in a way the runtime reader cannot reconstruct.

### 8.3 Delta updates and DLC

Future patch/DLC capabilities should include:

- Manifest-based package comparison.
- Reuse of unchanged content by content hash.
- Changed/new/deleted entry classification.
- Patch size estimation and full-update fallback.
- Atomic patch application and rollback on failure.
- Base-version and target-version constraints.
- DLC identity, dependency and compatibility declarations.
- Signature verification before applying any update.

Do not implement patching until the runtime package reader and update transaction model are specified.

## 9. Incremental cooking and content-addressed cache

A production cooker must avoid rebuilding unchanged content.

Cache key must include all output-affecting inputs, including:

- Source content digest.
- Asset cooker implementation/version.
- Platform and architecture.
- Cook profile and relevant settings.
- Toolchain/compiler/codec versions.
- Shader defines and feature capabilities.
- Dependency fingerprints.
- Output format version.

Requirements:

- Content-addressed immutable cache entries.
- Atomic cache writes and metadata validation.
- Concurrent-process safety and lock/lease strategy.
- Cache corruption detection and safe rebuild.
- Bounded disk usage and configurable eviction.
- Explainable cache hit/miss reasons.
- Cache statistics and reproducibility tests.
- No cache reuse when a required input fingerprint changes.

A timestamp-only cache is insufficient.

## 10. Job scheduler, cancellation and reliability

Evolve the current asynchronous export service toward a controlled scheduler:

- Multiple jobs with stable unique IDs and explicit lifecycle.
- Configurable concurrency and per-cooker resource limits.
- Dependency-aware stage scheduling.
- Thread-safe immutable snapshots or documented synchronization.
- Progress weighted by real work, not arbitrary stage percentages alone.
- Structured warnings/errors with stage, asset ID, source path and diagnostic code.
- Cancellation propagated to all active cookers.
- Clear distinction between cancellation before publication and cancellation after publication.
- Worker shutdown and join behavior that cannot deadlock the editor.
- No UI-thread blocking during normal export.
- Job logs and reports retained according to policy.

### Transactional output

Never expose a partially written final package:

1. Write to a unique temporary file/directory on the same filesystem where possible.
2. Flush and close all writers.
3. Reopen and verify the artifact.
4. Apply signing and final verification.
5. Atomically rename/publish to the requested destination.
6. Preserve or restore the previous valid artifact on failure.

Cancellation and crash recovery must leave a well-defined state. Reports must state whether an artifact was published.

## 11. Security requirements

Treat project files and package archives as potentially untrusted input.

Required protections:

- Canonical path validation and traversal rejection.
- Reject absolute paths, drive prefixes, UNC paths, alternate separators and malformed UTF-8.
- Reject duplicate normalized paths and conflicting case-folded paths where target filesystems require it.
- Defend against symlink/reparse-point escapes and time-of-check/time-of-use races.
- Use safe extraction rooted in a controlled destination directory.
- Reject archive entries that escape the destination after canonical resolution.
- Enforce limits on entry count, path length, file size, total uncompressed size, compression ratio and nesting/metadata sizes.
- Detect integer overflow in offsets, lengths and allocation calculations.
- Validate all reads/writes and truncated files.
- Avoid unbounded memory allocations; stream large files.
- Do not follow unexpected links during recursive collection.
- Do not overwrite unrelated files silently during extraction.
- Use temporary extraction and transactional publication.
- Verify hashes before trusting extracted content.
- Verify signatures before installing or applying release content.
- Keep private keys, tokens and secrets out of package contents, logs and source control.
- Fuzz package parsing, manifest parsing and path handling.

The current implementation already contains path checks, entry/path/size limits and hashing helpers. The roadmap is to formalize and test the complete threat model rather than assume these checks alone cover every extraction attack.

## 12. Build configurations and release profiles

Provide explicit versioned profiles:

| Profile | Purpose | Expected behavior |
|---|---|---|
| Development | Fast iteration | Useful diagnostics, fast cooking and optional debug data. |
| Test | Internal QA | Production-like content with test diagnostics and validation. |
| Profile | Performance measurement | Stable optimized content with profiling metadata where appropriate. |
| Shipping | Public distribution | Optimized runtime-only content, strict validation and signing policy. |
| DedicatedServer | Server runtime | Exclude client-only assets and include server-required resources. |
| Mobile | Android/mobile constraints | Device-compatible textures/audio, size/memory budgets and mobile metadata. |

Profiles must be data-driven, versioned, validated and reproducible. Do not silently change a profile's meaning between releases.

## 13. Validation and release quality gates

A successful export must pass the gates configured for its target:

- Project manifest is valid and supported.
- Startup scene and required startup Timeline exist and deserialize.
- Every required asset reference resolves.
- No forbidden editor-only dependency remains.
- Every selected asset has a successful cook result.
- Every cooked output is present and matches its recorded size/hash.
- Package index and offsets are in bounds and non-overlapping where required.
- Compression streams decode within declared limits.
- Manifest and package content agree.
- Signature is valid when release policy requires signing.
- Runtime compatibility requirements are satisfied.
- Package can be inspected and extracted safely in a clean temporary environment.
- Startup smoke test passes when a target runner is available.
- Size, memory and platform budgets are met or explicitly waived with a recorded reason.

Reports must distinguish **Passed**, **Failed**, **Warning**, **Skipped** and **Not Run**. A skipped smoke test must never be presented as a pass.

## 14. Testing strategy — mandatory

Create module-owned tests and register them with the repository's existing test infrastructure. Reuse canonical test frameworks and CMake conventions; do not create a competing test framework.

### 14.1 Unit tests

- GPACK header encoding/decoding.
- Version and feature compatibility.
- Manifest schema validation.
- UTF-8 path normalization and traversal rejection.
- Hash correctness and failure handling.
- Compression/decompression limits.
- Index/offset arithmetic and overflow rejection.
- Cache-key stability and invalidation.
- Cook-profile validation.
- Diagnostic code stability.

### 14.2 Integration tests

- Minimal valid project cook and extract round trip.
- Project with nested asset dependencies.
- Missing asset reference must fail with a useful diagnostic.
- Scene and Timeline references are included.
- Explicit inclusion list excludes unrelated assets.
- Corrupted payload fails verification.
- Manifest mismatch fails verification.
- Cancellation during discovery, cooking, writing and verification.
- Repeated identical build produces equivalent deterministic content.
- Changed input rebuilds only affected dependency closure.
- Failed export never replaces a previously valid final package.
- CLI exit codes and JSON output.
- Cross-platform package reader/writer interoperability.

### 14.3 Security and robustness tests

- Path traversal and absolute path archives.
- Duplicate and case-colliding paths.
- Symlink/reparse-point escape attempts.
- Truncated headers, indexes and payloads.
- Invalid offsets, huge lengths and integer overflow.
- Decompression bomb and excessive entry count.
- Malformed UTF-8 and invalid metadata.
- Corrupted hash and invalid signature.
- Fuzzing of package reader, extractor and manifest parser.
- Repeated cancellation and concurrent job stress.

### 14.4 Platform tests

- Build and run tests on each officially supported host.
- Verify cross-target cooking only when its required SDK/toolchain is installed.
- Test produced artifacts with the actual target runtime or device when available.
- Keep platform support claims tied to evidence and recorded test results.

## 15. Observability and diagnostics

Every job should produce:

- Stable job/build ID.
- Source project identity and source revision when available.
- Target platform, architecture and profile.
- Toolchain and cooker versions.
- Stage start/end times and duration.
- Per-asset status, input digest, output path, output size and output digest.
- Cache hit/miss and reason.
- Warnings, errors and stable diagnostic codes.
- Total source/cooked/package sizes and compression ratio.
- Verification and signing results.
- Publication status and output artifact identity.

Provide both JSON reports for tools and concise human-readable reports for the editor. Logs must be actionable, redacted and free of secrets.

## 16. Editor and user experience integration

The editor-facing packaging workspace should expose real operations backed by the public service:

- Target platform and architecture selector populated from registered capabilities.
- Build configuration/cook profile selector.
- Asset inclusion/exclusion preview with dependency reasons.
- Preflight validation panel.
- Stage-by-stage progress and current asset.
- Warnings/errors with navigation to the source asset.
- Cancel action with truthful cancellation state.
- Output location and artifact summary.
- Verify package action.
- Build history and report access.
- Package size breakdown and cache statistics.
- Future patch/DLC comparison workflow.

No decorative button or UI-only status is acceptable. Disable unavailable targets with an explicit reason. The editor must not duplicate cooker logic; it calls the same public service/CLI contracts.

## 17. CMake and integration requirements

- Keep the existing canonical module and existing `GPlatformRuntime` ownership model unless a repository-wide architectural decision explicitly changes it.
- Separate common sources from platform-specific sources.
- Link Windows libraries only in the Windows adapter target/source set.
- Register platform adapters conditionally and fail with a clear configuration message when a requested target cannot be built.
- Keep public headers self-contained and free of unnecessary platform headers.
- Install all supported public headers and any required package-format documentation.
- Register module tests with the existing test infrastructure.
- Avoid duplicate source registration and duplicate public ownership.
- Verify include paths, transitive dependencies and target linkage for all supported configurations.

## 18. Recommended implementation phases

### Phase 0 — Baseline and contracts
- Record current behavior and known limitations.
- Define GPACK format specification and compatibility policy.
- Define target platform matrix and support criteria.
- Define pipeline stages, result codes and diagnostic schema.
- Audit every dependency and its canonical owner.

**Exit gate:** architecture and public contracts reviewed; no speculative implementation claims.

### Phase 1 — Portability and reliability foundation
- Remove Windows APIs from common cooker logic.
- Introduce platform filesystem/crypto service boundaries.
- Make CLI argument and path handling portable.
- Add deterministic encoding and atomic package publication.
- Add module unit/integration tests and fixtures.

**Exit gate:** common code builds on each declared host; package round-trip and failure tests pass.

### Phase 2 — Real asset cooking
- Introduce asset-cooker registry and platform-cooker registry.
- Implement the first production cookers based on actual runtime asset readers.
- Start with the highest-priority supported asset types and expand systematically.
- Validate cooked outputs with the runtime's actual loaders.

**Exit gate:** no asset type is advertised as cooked unless a real transformation/validation path is integrated.

### Phase 3 — Compression and cache
- Add codec abstraction and bounded streaming compression.
- Add content-addressed cache and complete fingerprints.
- Add incremental dependency invalidation and cache metrics.

**Exit gate:** repeat builds reuse valid outputs; changed dependencies invalidate the correct outputs; corrupted cache entries are safely rejected.

### Phase 4 — Package security and release integrity
- Formalize reader/writer and extraction threat model.
- Add signature provider and trust policy.
- Add package inspect/list/verify commands.
- Add security tests and fuzz targets.

**Exit gate:** malformed/untrusted packages fail safely; signed release verification is tested.

### Phase 5 — Platform production profiles
- Add Windows, Android, Linux and macOS adapters according to actual runtime/toolchain support.
- Add platform asset formats and resource budgets.
- Add Development/Test/Profile/Shipping profiles.
- Add target smoke tests.

**Exit gate:** each claimed platform has recorded build, package verification and runtime evidence.

### Phase 6 — Advanced distribution
- Add chunks and streaming metadata.
- Add package diff and delta patch generation/application.
- Add DLC and optional content groups.
- Add deployment/distribution provider interfaces where required.

**Exit gate:** patch application is transactional, verifiable and rollback-safe.

### Phase 7 — Editor production workflow
- Integrate all controls with real service APIs.
- Add history, diagnostics, reports, size analysis and cancellation.
- Verify editor responsiveness during large exports.

**Exit gate:** no UI-only operation; end-to-end editor export matches CLI results.

## 19. Proposed module file map after evolution

This is a target map, not a statement that these files currently exist:

```text
AssetCooking/
├── CMakeLists.txt
├── README.md
├── ARCHITECTURE_FILE_MAP.md
├── GAME_PACKAGING_AND_COOKER_PROFESSIONAL_ROADMAP.md
├── docs/
│   ├── GPACK_FORMAT_SPECIFICATION.md
│   ├── PLATFORM_SUPPORT_MATRIX.md
│   ├── COOKER_PLUGIN_CONTRACT.md
│   ├── SECURITY_THREAT_MODEL.md
│   ├── BUILD_PROFILES.md
│   └── RELEASE_VALIDATION.md
├── include/GPlatform/Project/
│   ├── AssetCooker.hpp
│   ├── ProjectExportService.hpp
│   ├── PackagingTypes.hpp
│   ├── CookProfile.hpp
│   ├── CookPipeline.hpp
│   ├── IAssetCooker.hpp
│   ├── IPlatformCooker.hpp
│   ├── PackageReader.hpp
│   ├── PackageWriter.hpp
│   ├── PackageManifest.hpp
│   ├── PackageVerifier.hpp
│   ├── CookCache.hpp
│   ├── BuildReport.hpp
│   └── PackageDiff.hpp
├── src/
│   ├── AssetCooker.cpp
│   ├── ProjectExportService.cpp
│   ├── Pipeline/
│   ├── Dependency/
│   ├── Cookers/
│   ├── Platforms/
│   ├── Package/
│   ├── Security/
│   ├── Cache/
│   └── Reports/
├── tools/
│   ├── CookerMain.cpp
│   └── commands/
└── tests/
    ├── unit/
    ├── integration/
    ├── security/
    ├── fixtures/
    └── CMakeLists.txt
```

Do not create all folders/files as empty scaffolding. Add each when its contract and real implementation are ready.

## 20. Definition of Done

The system is not production-ready merely because a `.gpack` file can be generated.

A capability is complete only when all applicable statements are true:

- Public contract is documented and stable.
- Real implementation exists and is called by the end-to-end pipeline.
- Platform support is explicit and verified.
- Input validation and failure paths are handled.
- Output is deterministic where promised.
- Cancellation and cleanup are correct.
- Security constraints are tested.
- Unit and integration tests pass on the relevant targets.
- Runtime compatibility is verified.
- CLI/editor behavior is integrated and consistent.
- Reports describe actual results, including skipped/unavailable checks.
- No placeholder, fake success path or unconnected UI is counted as implementation.

## 21. Non-negotiable repository execution rules

For all future work on this GPlatform system:

1. Official repository: `https://github.com/melissaslimane2020/GPlatform`.
2. All repository changes must be committed directly to `main` only.
3. Never create a branch, switch branches, push to another branch or merge from another branch.
4. After any push, do not trigger, run, re-run, dispatch or otherwise start GitHub Actions/workflows. The repository owner starts workflows manually.
5. Do not claim implementation, integration, compilation, tests, runtime validation or visual verification unless each action was actually performed and its result observed.
6. Prefer real source-code fixes and integration over workflow-only changes.
7. Preserve canonical module ownership and Level 2 dependency direction.
8. Before adding a new file or API, inspect the repository for an existing canonical owner and reuse its public contract.
9. Do not introduce duplicate implementations, fake stubs, placeholder success paths or UI-only features.
10. Report changed files, commit SHA, actual verification performed, verification not performed and remaining risks.

## 22. External engineering reference

The staged distinction between build, cook, stage, package, deploy and run is also reflected in Epic's official Unreal Engine packaging documentation. It is a useful industry reference for separating pipeline responsibilities, not a requirement to copy Unreal's implementation:

- [Epic Games — Packaging Your Project](https://dev.epicgames.com/documentation/unreal-engine/packaging-your-project?lang=en-US)

---

## Final architectural recommendation

Prioritize the foundations in this order:

1. **Cross-platform separation and stable contracts.**
2. **A genuine platform-aware asset cooking pipeline.**
3. **A versioned, deterministic and safely readable package format.**
4. **Comprehensive tests and security hardening.**
5. **Incremental cooking, content-addressed cache and compression.**
6. **Signing, release validation and platform profiles.**
7. **Streaming, chunks, patches and DLC.**
8. **Full editor integration and distribution workflows.**

This order reduces architectural risk: advanced distribution features should be built on a portable cooker, a reliable package reader/writer, tested runtime compatibility and a trustworthy release pipeline—not on top of an archive operation alone.
