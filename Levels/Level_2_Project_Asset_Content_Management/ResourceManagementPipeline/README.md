# GPlatform Resource Management Pipeline

This directory owns runtime CPU resource residency and coordinates the hand-off of ready CPU payloads to renderer-owned resource stores.

## Implemented source

- `include/GPlatform/Renderer/ResourceRuntimeCache.hpp`
- `src/ResourceRuntimeCache.cpp`
- `include/GPlatform/Renderer/SnapshotAssetLoader.hpp`
- `src/SnapshotAssetLoader.cpp`

The cache provides bounded priority work scheduling, worker execution, request deduplication, immutable completion futures, RAII payload leases, project-epoch invalidation, retryable failures, estimated CPU residency accounting, and safe eviction when the cache is the sole payload owner.

## Snapshot-backed loading

`SnapshotAssetLoader` consumes a retained `shared_ptr<const AssetRegistrySnapshot>`, a copied project root, an asset ID, a resource kind, and a stop token. It does not retain or call `GameRuntime`, `AssetRegistry`, `ResourceManager`, or renderer objects.

It resolves every primary source through `SecureAssetPathResolver`. Model loading dispatches to the existing native-mesh, OBJ, or interchange import functions. Material-library and diffuse-texture dependencies discovered from imported meshes are resolved through the same project sandbox before being parsed/decoded. Material and texture requests use the existing AssetImportPipeline import functions.

## Runtime consumer integration

Level 5's `RuntimeAssetResolver` now captures a runtime asset snapshot on the caller thread and submits model/material/texture work to `ResourceRuntimeCache`. Its per-frame synchronization path only:
- enumerates referenced scene assets;
- submits missing requests;
- polls `TryStatus()` and acquires ready leases without waiting;
- publishes completed CPU payloads to the renderer through its existing setter APIs;
- removes resources no longer referenced by the scene.

It no longer calls `GameRuntime::LoadModelAsset`, `LoadMaterialAsset`, or `LoadTextureAsset` from frame synchronization. The renderer setters remain the boundary for renderer-owned GPU resource creation.

## Explicit limitations

- The snapshot is captured on the runtime owner/caller thread. `GameRuntime` itself is not made generally thread-safe by this API.
- The cache's CPU budget uses importer/source-size estimates, not measured allocator usage.
- The current dependency handling covers model material-library and diffuse-texture dependencies. It is not yet a general dependency graph, and dependency leases are not independently tracked.
- Per-consumer cancellation is not implemented. Dropping a resolver's pending handle does not cancel shared work.
- GPU upload/destruction queues, explicit render-thread command dispatch, GPU fences, device-reset recovery, streaming, and GPU memory budgeting are not implemented by this change. Existing renderer setter calls remain responsible for their own GPU work.
- No compile, CTest, runtime, GPU, sanitizer, or performance result is claimed for this revision.

## Ownership boundaries

- `AssetRegistry` owns project asset identity and immutable registry snapshots.
- `AssetImportPipeline` owns source-format parsing and decoding.
- `SecureAssetPathResolver` enforces project-root containment for source and dependency paths.
- `ResourceManagementPipeline` owns asynchronous CPU residency, request deduplication, epoch invalidation, and leases.
- Level 5 Renderer owns graphics API resources and GPU lifetime.
- `AssetCooking` owns offline cooking and packaging.

No second registry, importer, asset-reference repair service, cooker, or renderer implementation is introduced here.
