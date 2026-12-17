# Changelog

## 2026-12-16
- Added `RESOURCE_MANAGEMENT_PIPELINE_ARCHITECTURE_AND_ROADMAP.md` with the current-state audit, ownership boundaries, target runtime architecture, missing implementation inventory, verification criteria, and phased production roadmap.
- Corrected README and file map to distinguish the documented target API from implementation files that are not yet present in this module.
- Confirmed the module remains the sole canonical home for runtime resource residency coordination.
- No runtime source code or build integration was added in this documentation-only change.

## Previous history
- Centralized runtime asset resolution and renderer residency synchronization under ResourceManagementPipeline.
- Removed the previous root-level include/source locations.
- Updated the runtime renderer build source and include paths.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.


## 2026-12-17 — Snapshot-backed asynchronous runtime loading

- Added `SnapshotAssetLoader`, which loads model/material/texture CPU payloads using a retained immutable `AssetRegistrySnapshot` and copied project root. It never dereferences mutable `GameRuntime`, `AssetRegistry`, or `ResourceManager` state from a worker.
- Added sandbox-validated material-library and diffuse-texture dependency resolution for imported meshes, reusing the existing `AssetPipeline` import functions.
- Added `GameRuntime::CaptureAssetSnapshot()` to capture the registry snapshot, project root, and asset revision on the runtime owner thread.
- Migrated Level 5 `RuntimeAssetResolver` to submit `ResourceRuntimeCache` requests and poll non-blocking status during frame synchronization; synchronous `Load*Asset` calls were removed from that frame path.
- Added explicit resolver-held `ResourceLease` objects so cache eviction cannot drop the CPU residency lease while renderer-owned resources are still referenced.
- Registered `SnapshotAssetLoader.cpp` in `GPlatformRuntime`.
- Build, CTest, runtime, GPU, sanitizer, and benchmark execution remain unverified and are not claimed.

## 2026-12-17

- Added the first implemented CPU runtime residency core: typed resource keys/states/errors, bounded priority worker queue, in-flight deduplication, shared-future requests, RAII leases, project-epoch invalidation, retryable failures, CPU budget accounting, and safe eviction of unleased payloads.
- Integrated the implementation source into `GPlatformRuntime` and registered a focused lifecycle test executable under `GPLATFORM_BUILD_TESTS`.
- At that initial CPU-cache-only stage, renderer adoption, dependency graph, per-consumer cancellation, streaming, and cross-platform device-reset handling remained unimplemented; later entries below record the dependency and renderer-binding work.
- The new tests were added but have not been compiled or executed in this implementation pass.


## 2026-12-17 — Snapshot dependency graph and parent leases

- Added SnapshotAssetDependencyGraphBuilder to discover registry-backed OBJ/MTL Material and diffuse Texture dependencies from immutable snapshots, resolving every dependency through the project sandbox and rejecting missing or wrongly typed registry entries.
- Added worker-side graph discovery to SnapshotAssetLoader; frame synchronization consumes completed graph data and does not parse material libraries or inspect dependency files synchronously.
- Removed external diffuse-texture decoding from mesh payload loading. Material and texture dependencies are requested as independent cache entries and deduplicated with direct scene requests and across parent meshes.
- Added parent-scoped dependency lease sets. Releasing one parent drops only its own dependency leases; shared dependencies remain resident while another parent or direct scene consumer retains a lease.
- Added focused dependency graph test source and CTest registration for shared texture edges, missing registry dependencies, and dependency-count limits. Tests have not been compiled or run.
- OBJ/MTL dependencies are independently represented. Interchange material definitions embedded only in FBX/glTF importer output do not yet have independent registry identity; their external indexed textures are separated.
- No build, CTest, runtime, GPU, sanitizer, or benchmark result is claimed.

- Added one cache variant per named MTL material so multiple materials in a single .mtl file remain distinct and reusable; mesh draw batches bind to the matching material variant. Only material names referenced by the mesh are scheduled, and conflicting duplicate names across MTL libraries fail deterministically.
- Removed synchronous external texture decoding from renderer material/model setters. The renderer now attaches GPU texture views by the independently loaded texture asset ID as those resources become available.
- Extended cache tests to prove two parent leases share one dependency load, named material variants do not alias, and eviction occurs only after the final lease is released. Dependency graph tests cover shared textures, named material variants, missing indexed dependencies, and dependency-count limits.

## 2026-12-17 — Generic dependency topology and embedded Interchange resources

- Added a recursive generic dependency graph builder independent of concrete resource type. A caller-supplied discoverer expands arbitrary resource families; the builder deduplicates shared nodes, detects cycles, enforces maximum traversal depth and node count, and is exercised with Mesh/Material/Texture/Shader/Audio identities. The typed Mesh and Material builders also publish and validate this canonical generic topology.
- Split Assimp-imported FBX/glTF materials into independent runtime Material dependency nodes with deterministic parent-scoped IDs. Embedded images become independent Texture nodes; their immutable payloads are loaded through SnapshotAssetLoader::LoadEmbedded.
- Removed embedded texture ownership from the parent Mesh material records after dependency extraction, avoiding duplicate retention through the Mesh payload.
- Assigned deterministic fallback names to unnamed Assimp materials and made malformed/un-decodable embedded textures fail Interchange import rather than silently disappear.
- Added per-consumer request subscriptions to ResourceRuntimeCache. Cancelling one consumer leaves deduplicated work running while another subscriber remains; the final cancellation requests stop on the shared loader.
- Added tests for embedded dependency extraction/loading, arbitrary resource-family cycle/depth/node limits, independent consumer cancellation, shared-consumer continuation, and stale completion after project epoch changes. Existing shared-lease and final-lease eviction tests remain in place.\n- Added a CPU-only integration test that combines generic parent dependency edges, deduplicated shared texture loading, independent parent leases, final-lease eviction, and stale completion rejection after a project switch. Registered it with CTest.
- GPU upload/destruction queues, fences, and device-reset recovery remain unimplemented. No Configure, Build, CTest, runtime, GPU, sanitizer, or benchmark execution is claimed.
