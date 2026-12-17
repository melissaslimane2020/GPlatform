# Resource Management Pipeline — File Map

Authoritative directory: `Levels/Level_2_Project_Asset_Content_Management/ResourceManagementPipeline/`

| File | Responsibility | Status |
|---|---|---|
| `README.md` | Module purpose, implemented behavior, ownership boundaries and limitations | Updated |
| `ARCHITECTURE_FILE_MAP.md` | Canonical file map | Present |
| `CHANGELOG.md` | Module history | Updated |
| `RESOURCE_MANAGEMENT_PIPELINE_ARCHITECTURE_AND_ROADMAP.md` | Audit, target architecture, implementation status and remaining roadmap | Updated |
| `include/GPlatform/Renderer/ResourceRuntimeCache.hpp` | CPU residency keys, requests, states, leases, per-consumer cancellation, errors and cache API | Implemented; execution unverified |
| `src/ResourceRuntimeCache.cpp` | Bounded priority workers, deduplication, independent consumer cancellation, epoch invalidation and CPU budget eviction | Implemented; execution unverified |
| `include/GPlatform/Renderer/SnapshotAssetLoader.hpp` | Immutable-snapshot loader contract and typed CPU payload | Implemented; execution unverified |
| `src/SnapshotAssetLoader.cpp` | Snapshot-only source resolution, asynchronous model/material/texture import, and worker-side dependency graph discovery | Implemented; execution unverified |
| `include/GPlatform/Renderer/SnapshotAssetDependencyGraph.hpp` | Typed dependency nodes, embedded Interchange payloads, generic resource identities, edges, cycle/depth validation and snapshot graph-builder contract | Implemented; execution unverified |
| `src/SnapshotAssetDependencyGraph.cpp` | Sandbox-checked registry matching, named MTL variants, embedded material/texture extraction, deduplication, and generic graph cycle/depth/node limits | Implemented; execution unverified |
| `tests/ResourceRuntimeCacheTests.cpp` | Cache deduplication, named variant separation, shared dependency leases, per-consumer cancellation, eviction, epoch and shutdown tests | Added; not run |
| `tests/SnapshotAssetDependencyGraphTests.cpp` | Shared texture deduplication, named material variants, embedded Interchange payloads, generic cycles/depth/node limits, missing dependency and count-limit tests | Added; not run |\n| `tests/SnapshotAssetDependencyLifecycleTests.cpp` | Generic parent graph, shared child cache load, per-parent leases, final-lease eviction, and project-epoch stale completion | Added; not run |
| `../src/CMakeLists.txt` | Compiles cache, snapshot loader, and dependency graph into `GPlatformRuntime`; registers cache, dependency graph, and dependency lifecycle integration tests | Updated |
| `../../../../Level_5_Rendering_and_3D_Engine/RuntimeRenderer/include/GPlatform/Renderer/RuntimeAssetResolver.hpp` | Runtime resolver state and async request/lease ownership | Migrated |
| `../../../../Level_5_Rendering_and_3D_Engine/RuntimeRenderer/src/Renderer/RuntimeAssetResolver.cpp` | Snapshot capture, non-blocking polling, and renderer publication | Migrated; compile/runtime unverified |
| `../../../../../../include/GPlatform/Runtime/GameRuntime.hpp` | Caller-thread capture of root, registry snapshot and asset revision | Updated |

The Asset Registry, Asset Import Pipeline, Asset Reference Resolution, Async Media Processing, and Asset Cooking modules remain separate upstream services with their own authoritative directories. They are dependencies, not alternate runtime residency managers.

## Verified design boundaries and remaining work

- Workers receive a retained immutable `AssetRegistrySnapshot` and copied project root, never a live `GameRuntime`, `AssetRegistry`, or `ResourceManager` reference.
- Frame synchronization submits requests and polls only non-blocking completion APIs; it does not invoke synchronous `GameRuntime::Load*Asset` methods.
- Resolver-held `ResourceLease` values preserve cache residency while renderer resources remain referenced.
- GPU upload/destruction queues, explicit render-thread dispatch, fences/device-reset recovery, automatic discovery/load adapters for resource families beyond Mesh/Material/Texture, measured allocation accounting, and streaming remain unimplemented. Embedded Interchange materials are independent runtime nodes, not persistent registry records. Renderer material and texture GPU uploads still occur through the existing render-thread setter calls; a bounded GPU upload/destruction queue and fence-based retirement are not implemented.
- No Configure, Build, CTest, runtime, GPU, sanitizer, or benchmark execution is claimed.

## Architecture and placement rules

- Level 2 may depend on systems in Level 2 and all lower levels. No level may depend on a higher level.
- Same-level dependencies must use documented public contracts and remain acyclic.
- Changes to this module's public contracts may affect higher-level consumers; document compatibility and migration.
- Lower levels must never acquire dependencies on this module.
- Keep one authoritative implementation under this directory; do not create parallel copies.
- Distinguish implemented, integrated, partial, planned, and unverified work.
