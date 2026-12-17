# GPlatform Resource Management Pipeline

This directory owns runtime CPU resource residency and coordinates the hand-off of ready CPU payloads to renderer-owned resource stores.

## Implemented source

- `include/GPlatform/Renderer/ResourceRuntimeCache.hpp`
- `src/ResourceRuntimeCache.cpp`
- `include/GPlatform/Renderer/SnapshotAssetLoader.hpp`
- `src/SnapshotAssetLoader.cpp`
- `include/GPlatform/Renderer/SnapshotAssetDependencyGraph.hpp`
- `src/SnapshotAssetDependencyGraph.cpp`

The cache provides bounded priority work scheduling, worker execution, request deduplication, immutable completion futures, RAII payload leases, project-epoch invalidation, retryable failures, estimated CPU residency accounting, and safe eviction when the cache is the sole payload owner.

## Snapshot-backed loading

`SnapshotAssetLoader` consumes a retained `shared_ptr<const AssetRegistrySnapshot>`, a copied project root, an asset ID, a resource kind, and a stop token. It does not retain or call `GameRuntime`, `AssetRegistry`, `ResourceManager`, or renderer objects.

It resolves every primary source through `SecureAssetPathResolver`. Model loading dispatches to the existing native-mesh, OBJ, or interchange import functions. Mesh and material loads build a registry-backed dependency graph on cache workers. OBJ material libraries become independent Material nodes, with one cache variant per named material in an MTL file, and diffuse images become independent Texture nodes. Every edge is resolved through `SecureAssetPathResolver` and matched to the immutable registry snapshot; missing or incorrectly typed registry dependencies fail graph construction instead of silently becoming embedded resources. Texture bytes are no longer decoded as part of mesh loading or synchronously inside the renderer's material setter. Mesh draw batches bind to their named material variant and texture asset ID; renderer-side resource maps attach the GPU views when each dependency becomes resident.

## Runtime consumer integration

Level 5's `RuntimeAssetResolver` now captures a runtime asset snapshot on the caller thread and submits model/material/texture work to `ResourceRuntimeCache`. Its per-frame synchronization path only:
- enumerates referenced scene assets;
- submits missing requests;
- polls `TryStatus()` and acquires ready leases without waiting;
- publishes completed CPU payloads to the renderer through its existing setter APIs;
- removes resources no longer referenced by the scene.

It no longer calls `GameRuntime::LoadModelAsset`, `LoadMaterialAsset`, or `LoadTextureAsset` from frame synchronization. Dependency requests are submitted through the same `ResourceRuntimeCache` keys as direct scene references, so shared dependencies deduplicate across parent meshes and standalone scene components. Each parent retains a separate lease for every dependency it uses; removing one parent releases only that parent's leases. The renderer setters remain the boundary for renderer-owned GPU resource creation.

## Explicit limitations

- The snapshot is captured on the runtime owner/caller thread. `GameRuntime` itself is not made generally thread-safe by this API.
- The cache's CPU budget uses importer/source-size estimates, not measured allocator usage.
- The current typed graph covers Mesh -> named MTL Material variant -> Texture, plus direct Mesh -> Texture edges. It is not yet a general recursive graph for skeletons, animations, shaders, or arbitrary plugin resource types; general cycle detection is therefore still future work.
- Registry-backed OBJ/MTL material and diffuse-texture dependencies are independent cache entries with parent-scoped leases. Interchange materials that exist only inside an imported FBX/glTF scene remain part of that mesh payload because the registry has no independent asset identity for those embedded material definitions; their external textures are still separated when indexed.
- Per-consumer cancellation is not implemented. Dropping a resolver's pending handle does not cancel shared work.
- GPU upload/destruction queues, explicit render-thread command dispatch, GPU fences, device-reset recovery, streaming, and GPU memory budgeting are not implemented by this change. Existing renderer setter calls remain responsible for their own GPU work.
- Focused dependency graph tests cover shared texture deduplication, material-to-texture edges, missing registry dependencies, and dependency-count limits. They were added but have not been compiled or executed.
- No compile, CTest, runtime, GPU, sanitizer, or performance result is claimed for this revision.

## Ownership boundaries

- `AssetRegistry` owns project asset identity and immutable registry snapshots.
- `AssetImportPipeline` owns source-format parsing and decoding.
- `SecureAssetPathResolver` enforces project-root containment for source and dependency paths.
- `ResourceManagementPipeline` owns asynchronous CPU residency, request deduplication, epoch invalidation, and leases.
- Level 5 Renderer owns graphics API resources and GPU lifetime.
- `AssetCooking` owns offline cooking and packaging.

No second registry, importer, asset-reference repair service, cooker, or renderer implementation is introduced here.
