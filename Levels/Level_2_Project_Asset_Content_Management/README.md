# Level 2: Project, Asset, and Content Management

## المستوى الثاني: إدارة المشاريع والأصول والمحتوى

Level 2 is the authoritative home for the nine project/asset/content systems listed below. The inventory is based on the actual module directories and their public READMEs, not on naming conventions or planned architecture.

هذا المستوى هو المالك المعماري للأنظمة التسعة الموجودة فعلياً في هذا المسار. أسماء الوحدات أدناه ومسؤولياتها مستمدة من ملفاتها وواجهاتها الموثقة.

## Complete system inventory

| # | System and canonical owner | Exclusive responsibility / owned capabilities | Direct dependencies and integration contracts |
|---|---|---|---|
| 1 | **AssetCooking** — `AssetCooking/` | Project export orchestration, explicit asset selection, dependency-aware package assembly/cooking, GPACK serialization and extraction, package integrity validation, export reports, and the `GPlatformCooker` CLI. This is the Level 2 owner of cooker/export implementation; it is not the runtime renderer or a second importer. | Consumes ProjectManagement/project document contracts, AssetRegistry identity and snapshots, DependencyExtraction graphs, Scene/Timeline serialization/reference inputs, and lower-level platform services. Higher-level runtime systems consume its ready package contracts; they do not own or duplicate this cooker. |
| 2 | **AssetImportPipeline** — `AssetImportPipeline/` | Source asset ingestion and conversion: native mesh, OBJ/MTL, Assimp interchange formats (including enabled FBX/glTF/GLB), image and embedded-texture decoding, material/mesh conversion, CIR interchange, importer/decoder registries, secure source reads, content-addressed blobs, and dependency-aware import artifacts/cache. | Uses AssetRegistry for identity/type/path lookup; Level 1 ResourceManager and JobSystem facilities; Modeling mesh serialization; Assimp and image-decoder adapters. Its artifact freshness logic consumes DependencyExtraction. It does not own the registry, generic resource residency, or package cooking. |
| 3 | **AssetReferenceResolution** — `AssetReferenceResolution/` | Canonical durable asset-reference resolution and rebinding: GUID-first resolution, expected-type and SHA-256 checks, safe legacy-path/content recovery, project namespace validation, immutable-snapshot batch validation, diagnostics/provenance, secure open handles, and transactional rebind plan integration/undo contracts. | Uses AssetRegistry immutable snapshots and secure file access. Publishes the shared `AssetReference` contract consumed by Registry, Scene, Timeline and ProjectManagement. ProjectManagement coordinates persistence of affected documents; this module owns the resolution rules, not project-wide document transactions. |
| 4 | **AssetRegistry** — `AssetRegistry/` | The single authoritative project asset index: recursive asset discovery, persistent GUIDs/tombstones, type/path/size/time records, SHA-256 identity and duplicate lookup, metadata persistence, safe path validation, byte loading through the shared resource manager, and generation-stamped immutable snapshots. | Uses Level 1 GUID and ResourceManager facilities and consumes MediaMetadataExtraction through its neutral extraction contract. AssetReferenceResolution, AssetImportPipeline, DependencyExtraction, ResourceManagementPipeline, ProjectManagement and AssetCooking consume its public records/snapshots; none may create a competing asset index. |
| 5 | **AsyncMediaProcessing** — `AsyncMediaProcessing/` | Media-specific background job orchestration and lifecycle, priority scheduling, progress/status snapshots, cooperative cancellation, retry/recovery journal, image/video thumbnails, audio waveforms, and content-keyed artifact cache with quota eviction and atomic publication. | Uses Level 1 JobSystem/threading facilities, AssetRegistry asset identity, MediaMetadataExtraction contracts where metadata is needed, and Windows BCrypt/WIC/Media Foundation backend services. It does not own generic job scheduling, asset identity, metadata extraction, Media Library file-operation policy, or UI. |
| 6 | **DependencyExtraction** — `DependencyExtraction/` | The single authoritative asset dependency-discovery engine: format dispatch/parsing, secure URI/path normalization, registry-to-file matching, iterative transitive traversal, cycle/resource-limit enforcement, cancellation, deterministic graph results, structured diagnostics and edge provenance. It returns a graph; it does not decide packaging policy. | Consumes explicit root asset IDs and an AssetRegistry snapshot/records, plus secure project-root file access and registered format parsers (including Assimp and JSON support). AssetCooking uses its graph for package selection; AssetImportPipeline uses it for transitive artifact freshness. |
| 7 | **MediaMetadataExtraction** — `MediaMetadataExtraction/` | The neutral typed media-metadata contract and its Windows WIC/Media Foundation implementation: signature-based kind detection, bounded typed metadata, ICC payloads, per-stream audio/video properties, provenance, diagnostics, cancellation checkpoints and extraction limits. | Provides a neutral API consumed by AssetRegistry, which persists returned metadata and remains the owner of SHA-256 and asset identity. Uses Windows WIC/Media Foundation platform APIs; it does not own project indexing, thumbnails, waveform processing, or UI. |
| 8 | **ProjectManagement** — `ProjectManagement/` | Project creation/open/close and identity; manifest/settings; project documents and persistence; autosave/recovery; coordinated crash-recoverable file transactions; Scene/Timeline asset-reference collection/rebinding orchestration and restart-safe undo. | Consumes AssetRegistry and AssetReferenceResolution public contracts, Level 1 persistence/platform facilities, and the relevant Scene/Timeline document serialization contracts. AssetRegistry remains the sole index owner; AssetReferenceResolution remains the sole reference-resolution owner; the independent Timeline Engine remains owned by its designated level. |
| 9 | **ResourceManagementPipeline** — `ResourceManagementPipeline/` | Runtime CPU resource residency: bounded priority cache/work scheduling, deduplicated requests, immutable completion futures, consumer-scoped cancellation, project-epoch invalidation, retryable failures, CPU residency estimates, safe eviction/leases, and snapshot-backed resource/dependency graph loading. | Consumes retained AssetRegistry snapshots, AssetImportPipeline loaders, and secure project-path resolution. It publishes ready CPU payloads to renderer-owned APIs; the renderer owns GPU objects and GPU lifetime. It does not own import parsing, persistent asset identity, package cooking, or GPU submission/lifetime. |

## Ownership boundaries and non-duplication

- **Asset identity and index:** `AssetRegistry/` only. No other Level 2 system may create a competing project asset database, GUID index, or persistent registry.
- **Durable references:** `AssetReferenceResolution/` owns resolution/recovery/rebind semantics and the shared `AssetReference` contract. `ProjectManagement/` owns project-document transaction orchestration and persistence of the actual Scene/Timeline files.
- **Source decoding/import:** `AssetImportPipeline/` owns format import and decoding. Metadata extraction is delegated to `MediaMetadataExtraction/`; media derivatives/jobs are delegated to `AsyncMediaProcessing/`.
- **Dependency graph:** `DependencyExtraction/` discovers and validates reachable dependencies. Callers such as `AssetCooking/` decide what to do with the result.
- **Offline export and package cooking:** `AssetCooking/` owns the Level 2 implementation and `GPlatformCooker` CLI. Level 6 is a consumer of runtime-ready package contracts, not a parallel owner of this module's source or executable.
- **CPU residency versus GPU lifetime:** `ResourceManagementPipeline/` owns CPU payload scheduling/residency and leases. The renderer owns GPU resource creation, submission, synchronization and destruction.
- **Media job orchestration versus generic jobs:** `AsyncMediaProcessing/` owns media-specific work; generic scheduling primitives remain in Level 1 Foundation.

## Dependency direction and integration rules

1. Level 2 systems may depend on Level 1 services and on other Level 2 systems only through their documented public contracts. Dependencies between Level 2 systems must follow the acyclic same-level integration rules below. A Level 2 module must not acquire a dependency on any higher level.
2. Same-level dependencies must remain acyclic. The intended service direction is:
   - `AssetRegistry` → `MediaMetadataExtraction` (Registry consumes the neutral provider contract; the extractor itself remains Registry-independent).
   - `AssetRegistry` → `AssetReferenceResolution` / `DependencyExtraction` / import and runtime consumers (consumers use registry contracts; ownership does not flow back into Registry).
   - `AssetImportPipeline` → `DependencyExtraction` for transitive dependency-aware artifact analysis.
   - `AssetCooking` → `AssetRegistry` + `DependencyExtraction` + project/document input contracts.
   - `ProjectManagement` → `AssetRegistry` + `AssetReferenceResolution` for project-wide persistence/rebinding workflows.
   - `ResourceManagementPipeline` → `AssetRegistry` + `AssetImportPipeline` for snapshot-backed CPU loading.
   - `AsyncMediaProcessing` consumes Registry identity and the metadata contract; it does not become an owner of either.
3. Arrows describe API consumption, not ownership transfer. A provider must not depend back on its consumer. Where a module exposes an adapter for a legacy API, that adapter must not invert the architectural dependency.
4. Higher levels consume Level 2 capabilities through public APIs/contracts. They must not place duplicate implementations under their own directories or make Level 2 depend upward.
5. Lower levels provide services through their own public APIs/events and never acquire dependencies on Level 2.
6. Changes to Level 2 public contracts can affect every higher-level consumer. Document compatibility, schema/version changes, migration, and verification impact with the owning module.

## Canonical placement

Each system's implementation, public headers, tests, build integration and system-specific documentation belong in its named directory under this level. Do not move modules, create parallel authoritative copies, or infer ownership from a consumer's directory. Repository-level CMake may register a module, but it does not transfer module ownership.

## Verification and status discipline

- A source file, test fixture, or CTest registration is not proof that a build or test has passed.
- Module READMEs currently identify several suites as source-registered but not yet executed on the supported Windows/MSVC toolchain. Do not report those builds, CTest runs, runtime checks, GPU checks, or performance measurements as successful unless they have actually been run and their results recorded.
- Keep implemented, partially supported, planned, and unverified behavior distinct. In particular, dependency-format coverage, metadata-format coverage, and resource/GPU boundaries must retain the limitations documented by their owning modules.
- Repository workflows are not started as part of repository edits. The repository owner runs workflows manually.
