# GPlatform Resource Management Pipeline

This directory owns runtime CPU resource residency and coordinates the hand-off of ready CPU payloads to renderer-owned resource stores.

## Implemented source

- `include/GPlatform/Renderer/ResourceRuntimeCache.hpp`
- `src/ResourceRuntimeCache.cpp`
- `include/GPlatform/Renderer/SnapshotAssetLoader.hpp`
- `src/SnapshotAssetLoader.cpp`
- `include/GPlatform/Renderer/SnapshotAssetDependencyGraph.hpp`
- `src/SnapshotAssetDependencyGraph.cpp`

The cache provides bounded priority work scheduling, worker execution, request deduplication, immutable completion futures, RAII payload leases, per-consumer cancellation, project-epoch invalidation, retryable failures, estimated CPU residency accounting, and safe eviction when the cache is the sole payload owner. A consumer cancellation stops the shared loader only after the final logical request subscription releases it. Stop callbacks are invoked after releasing cache/entry locks so callback code may safely re-enter cache APIs.

## Snapshot-backed loading

`SnapshotAssetLoader` consumes a retained `shared_ptr<const AssetRegistrySnapshot>`, a copied project root, an asset ID, a resource kind, and a stop token. It does not retain or call `GameRuntime`, `AssetRegistry`, `ResourceManager`, or renderer objects.

It resolves every primary source through `SecureAssetPathResolver`. Model loading dispatches to the existing native-mesh, OBJ, or interchange import functions. Mesh and material loads build dependency graphs on cache workers. OBJ material libraries become independent Material nodes, with one cache variant per named material in an MTL file, and diffuse images become independent Texture nodes. FBX/glTF materials discovered by Assimp are now copied into independent parent-scoped Material nodes with deterministic IDs derived from the mesh asset ID and importer material index; embedded image bytes are represented by independent Texture nodes. The parent Mesh payload drops its embedded texture pointer after graph construction, so it does not retain a second copy. Every file-backed edge is resolved through `SecureAssetPathResolver` and matched to the immutable registry snapshot; missing or incorrectly typed registry dependencies fail graph construction. Importer-owned embedded FBX/glTF subresources take the explicit synthetic-node path and never masquerade as indexed files. Texture bytes are no longer decoded as part of mesh loading or synchronously inside the renderer's material setter. Mesh draw batches bind to their named material variant and texture asset ID; renderer-side resource maps attach the GPU views when each dependency becomes resident.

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
- The graph now has a recursive generic builder accepting arbitrary resource-type identities through a dependency-discovery callback. It performs recursive expansion, shared-node deduplication, cycle detection, maximum-depth enforcement, and node-count limits. The currently integrated source-discovery/load adapters still cover Mesh, Material, and Texture; adapters for skeletons, animations, shaders, audio, and arbitrary plugin resources remain future work.
- Registry-backed OBJ/MTL material and diffuse-texture dependencies are independent cache entries with parent-scoped leases. FBX/glTF embedded materials and embedded images are also independent cache entries using deterministic parent-scoped runtime identities; they are not inserted into the persistent AssetRegistry because they have no standalone source file/GUID.
- `ResourceRequest::CancelConsumer()` releases one logical subscription. Shared work is cancelled only when the final consumer releases its subscription; dropping one resolver handle does not cancel work still needed by another consumer.
- GPU upload/destruction queues, explicit render-thread command dispatch, GPU fences, device-reset recovery, streaming, and GPU memory budgeting are not implemented by this change. Existing renderer setter calls remain responsible for their own GPU work.
- Focused dependency graph tests cover shared texture deduplication, named MTL variants, embedded material/texture node creation and loading, arbitrary resource-type cycle detection, depth/node limits, missing registry dependencies, and dependency-count limits. Cache tests cover shared-parent leases, final-lease eviction, project-epoch stale completion, retry after final-consumer cancellation, and independent consumer cancellation. A separate CPU-only dependency lifecycle integration test joins generic graph validation with shared cache residency, parent lease release, eviction, and project switching. These tests were added but have not been compiled or executed.
- No compile, CTest, runtime, GPU, sanitizer, or performance result is claimed for this revision.

## Ownership boundaries

- `AssetRegistry` owns project asset identity and immutable registry snapshots.
- `AssetImportPipeline` owns source-format parsing and decoding.
- `SecureAssetPathResolver` enforces project-root containment for source and dependency paths.
- `ResourceManagementPipeline` owns asynchronous CPU residency, request deduplication, epoch invalidation, and leases.
- Level 5 Renderer owns graphics API resources and GPU lifetime.
- `AssetCooking` owns offline cooking and packaging.

No second registry, importer, asset-reference repair service, cooker, or renderer implementation is introduced here.
