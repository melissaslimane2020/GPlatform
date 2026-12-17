# GPlatform Resource Management Pipeline

This directory is the canonical ownership boundary for runtime resource residency and renderer-resource lifetime coordination.

## Current repository status

The module now contains a real CPU-side runtime residency core in addition to its architecture documents. The core is compiled into `GPlatformRuntime` and has a dedicated test executable when `GPLATFORM_BUILD_TESTS=ON`. The implementation is deliberately a first safe slice: it does not yet claim renderer/GPU integration or full runtime-consumer adoption.

## Implemented public CPU residency API

- `include/GPlatform/Renderer/ResourceRuntimeCache.hpp`
- `src/ResourceRuntimeCache.cpp`
- Namespace: `GPlatform::Resources`
- Main type: `ResourceRuntimeCache`

The cache provides:
- A stable key containing asset ID, asset revision, importer version, project epoch, resource kind, and variant.
- Explicit request states and stable error codes.
- Bounded priority scheduling with worker threads and stop-token-aware loaders.
- In-flight and resident request deduplication.
- Shared-future completion and RAII `ResourceLease` ownership without exposing raw lifetime-sensitive pointers.
- Project-epoch invalidation that prevents late results from being published into a newly opened project.
- Estimated CPU-residency accounting, configurable budgets, and eviction only when the cache is the sole payload owner.
- Retry after failed, cancelled, stale, or evicted entries.
- Runtime counters for queue/load/residency, cache hits, deduplication, eviction, and stale completions.

`ResourceRuntimeCache` is a CPU residency primitive. It is not yet the renderer's GPU resource owner, and the existing Level 5 `RuntimeAssetResolver` has not yet been migrated to this canonical module. The latter remains a synchronous consumer-side resolver and is explicitly a migration target, not evidence of this cache being integrated into frame rendering.

The module is compiled as part of `GPlatformRuntime`. A focused `GPlatformResourceRuntimeCacheTests` target is registered when `GPLATFORM_BUILD_TESTS=ON`.

## Responsibilities

- Discover model/material/texture and other supported resource references from runtime consumers.
- Resolve stable asset IDs through the authoritative project asset services.
- Coordinate asynchronous loading and reuse resident resources.
- Track ownership, dependencies, revisions, and resource generations.
- Coordinate renderer/GPU upload and safe release through renderer-owned APIs.
- Enforce CPU/GPU memory budgets and safe eviction.
- Invalidate stale residency on project changes, asset revisions, and graphics-device resets.
- Expose diagnostics and measurable lifecycle state.

## Ownership boundaries

- `AssetRegistry` owns authoritative project asset identity and indexing.
- `AssetImportPipeline` owns source-format decoding and conversion.
- `AssetReferenceResolution` owns durable reference repair and validation.
- `AssetCooking` owns offline target packaging/cooking.
- `AsyncMediaProcessing` owns its media-analysis jobs and generated artifacts.
- `ResourceManagementPipeline` owns runtime residency coordination and renderer-resource lifetime orchestration; it must not duplicate upstream services or renderer internals.

No competing authoritative runtime resolver or cache-lifetime coordinator may be introduced outside this directory.

## Architecture constraints

- Level 2 may depend on Level 2 and lower levels only; no higher-level dependency.
- Same-level dependencies must use documented public contracts and remain acyclic.
- All authoritative implementation and tests for this system belong under this module.
- Never claim a capability is implemented or verified without source, integration, and test evidence.
