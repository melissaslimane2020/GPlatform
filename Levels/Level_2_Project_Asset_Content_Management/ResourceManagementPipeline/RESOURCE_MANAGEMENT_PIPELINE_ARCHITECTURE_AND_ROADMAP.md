# Resource Management Pipeline — Architecture Audit & Professional Roadmap

**Repository:** `melissaslimane2020/GPlatform`  
**Level:** `Level_2_Project_Asset_Content_Management`  
**Canonical module:** `ResourceManagementPipeline`  
**Review basis:** repository contents inspected on 2026-12-16  
**Document status:** architecture specification and implementation roadmap; it is not evidence that the proposed runtime features already exist.

---

## Implementation status update — 2026-12-17

The following implementation has now been added on `main`:

- `ResourceRuntimeCache` implements bounded worker scheduling, in-flight/resident deduplication, request futures, leases, project-epoch invalidation, retryable failures, estimated CPU budgeting, and safe cache eviction.
- `SnapshotAssetLoader` consumes an immutable `AssetRegistrySnapshot` and copied project root. It does not access mutable `GameRuntime`, `AssetRegistry`, or `ResourceManager` state from workers.
- Snapshot loading uses the existing `SecureAssetPathResolver` and `AssetPipeline` static import functions for native meshes, OBJ, interchange models, named MTL material variants, diffuse textures, materials, and textures.
- `SnapshotAssetDependencyGraphBuilder` discovers sandbox-validated Mesh -> named Material variant -> Texture edges on cache workers. Registry-backed dependencies are resolved against the immutable snapshot; FBX/glTF embedded materials and embedded images receive deterministic parent-scoped runtime identities and immutable payload nodes.
- `SnapshotGenericDependencyGraphBuilder` recursively expands arbitrary resource-type identities through a caller-supplied discoverer, deduplicates shared nodes, detects cycles, and enforces maximum depth and node count. Typed automatic source-discovery/loading adapters are currently integrated for Mesh, Material, and Texture.
- Material variants and texture assets use independent `ResourceRuntimeCache` keys. Parent-scoped lease sets retain shared dependencies per parent, while cache request deduplication shares one load across consumers. `ResourceRequest::CancelConsumer()` releases one logical subscription and stops the shared worker only after the final subscriber releases it.
- Mesh draw batches carry material-variant and texture asset IDs. Renderer setters now bind independently uploaded texture views and do not invoke the texture importer synchronously from `SetMaterialAsset` or external-texture handling in `UploadModel`.
- `GameRuntime::CaptureAssetSnapshot()` captures the root path, registry snapshot, and runtime asset revision on the caller thread.
- Level 5 `RuntimeAssetResolver` now submits cache requests and polls only non-blocking `TryStatus()` / `TryAcquire()` during synchronization. It publishes ready CPU payloads to the renderer through existing setters and does not call the synchronous `GameRuntime::Load*Asset` methods in the frame path.
- The Level 2 runtime target compiles `SnapshotAssetLoader.cpp` and `SnapshotAssetDependencyGraph.cpp`, and registers focused cache and dependency graph tests.

### Remaining gaps and verification boundary

- The renderer's existing setter methods remain the GPU integration boundary. This change does not introduce an explicit GPU upload/destruction queue, render-thread command queue, upload budget, fences, or device-reset recovery.
- The snapshot is safe to retain after capture, but `GameRuntime` itself remains owner-thread-affine and is not generally thread-safe.
- The recursive generic graph builder supports arbitrary resource-type identities through discovery callbacks, with shared-node deduplication, cycle detection, longest-path depth enforcement, and node-count limits. Automatic typed source-discovery/load adapters beyond Mesh, Material, and Texture (for example skeletons, animations, shaders, audio, and plugin resources) remain unimplemented.
- FBX/glTF embedded materials and embedded images are now separate runtime cache nodes with deterministic identities derived from the parent mesh asset ID and importer material index. They are not persistent AssetRegistry records because they have no standalone source asset.
- Per-consumer cancellation is now implemented at the cache request-subscription level. Resolver map erasure releases its subscription; a shared loader continues while any other subscription remains.
- The renderer still performs GPU object creation through its existing setter calls on the caller/render thread. A bounded GPU upload/destruction queue, fence-based retirement, and device-reset recovery remain unimplemented.
- CPU memory accounting remains estimate-based, not allocator-measured. GPU budgeting, streaming, diagnostics UI, and performance benchmarks remain future work.
- Source files, CMake wiring, focused graph/cache tests, and a CPU-only dependency lifecycle integration test have been added, but no Configure, Build, CTest, runtime, GPU, sanitizer, or benchmark execution is claimed for this revision.

## 1. Executive assessment

The Resource Management Pipeline must be the runtime layer that turns project asset identities and imported/cooked asset data into safely owned, efficiently resident CPU and GPU resources. It is not another asset browser, registry, importer, reference resolver, or cooker.

At the initial review revision, this directory contained only documentation. That assessment is historical and has been superseded by the implementation status update above. The module now contains the CPU residency cache and immutable-snapshot loader. The Level 5 runtime consumer has also been migrated to non-blocking cache requests, while renderer GPU lifetime remains owned by Level 5.

**Current assessment:** asynchronous CPU loading, recursive generic dependency traversal, cycle/depth/node validation, independent FBX/glTF material and embedded-texture cache nodes, per-consumer cancellation, variant-aware MTL residency, and parent-scoped dependency leases now exist in source and build wiring. Compilation and execution are still unverified; automatic discovery for additional resource families, GPU upload orchestration, device recovery, and other roadmap items remain open.

## 2. What this system owns

The module should own runtime resource residency and lifetime coordination:

1. Resolve stable asset identities against the active project asset services.
2. Accept requests for typed runtime resources (mesh, material, texture, audio, shader, animation, video/streaming data as supported by engine capabilities).
3. Deduplicate equivalent in-flight and completed loads.
4. Schedule CPU decode/creation work away from latency-sensitive frame work.
5. Transfer GPU creation and destruction to the correct graphics-context/render-thread boundary.
6. Track references, leases, dependencies, generations, and project/device epochs.
7. Keep resources resident while required and release them safely when no longer needed.
8. Enforce configurable CPU/GPU memory budgets and pressure policies.
9. Support asynchronous completion, cancellation, priority changes, and failure recovery.
10. Expose diagnostics, profiling counters, and deterministic tests.

It must **not** own:
- Project asset identity, canonical GUID generation, or the authoritative asset index (AssetRegistry).
- Source-format decoding/import conversion (AssetImportPipeline).
- Durable stale-reference repair policy (AssetReferenceResolution).
- Offline platform cooking/package authoring (AssetCooking).
- Generic media metadata extraction or thumbnail/waveform job ownership (MediaMetadataExtraction / AsyncMediaProcessing), except by consuming their documented outputs.
- Renderer internals or graphics API context ownership.

## 3. Existing Level 2 systems and integration boundaries

The repository currently has separate neighboring modules. Their inspected public headers establish these contracts and boundaries:

| Existing module | Observed public API / responsibility | Resource pipeline integration |
|---|---|---|
| `AssetRegistry` | `GPlatform::Project::AssetRegistry`, `AssetRecord`, `AssetQuery`, `FindById`, `FindByPath`, `LoadBytesById` | Source of canonical asset records and project identity. Do not build a second registry. |
| `AssetImportPipeline` | `GPlatform::Project::AssetPipeline`, model/texture/material load and import APIs | Supplies imported CPU-side asset payloads or a clearly versioned loader adapter. Avoid reimplementing importers. |
| `AssetReferenceResolution` | `AssetReferenceResolver`, GUID/path/content-hash resolution and validation | Resolves durable references before runtime load; resource manager consumes the resolved identity. |
| `AsyncMediaProcessing` | `MediaProcessingService`, queued jobs, cancellation, snapshots, generated thumbnail/waveform references | Reuse for editor/media analysis jobs; do not create a competing general media processor. Runtime streaming still needs its own bounded I/O/decode scheduling contract where appropriate. |
| `AssetCooking` | `AssetCooker`, `ProjectExportService`, package cook/extract APIs | Runtime consumes validated cooked manifests/packages; it must not cook assets during normal frame execution. |
| `Core::ResourceManager` | Referenced by AssetRegistry and AssetImportPipeline headers | Inspect its actual contract and ownership before choosing adapters; do not assume it already supplies the full renderer residency lifecycle. |

The current headers demonstrate useful upstream capabilities, but they do not by themselves prove a complete runtime residency system. Before implementation, inspect the actual lower-level `Core::ResourceManager` implementation and the renderer's model/material/texture stores, threading rules, and graphics-context lifecycle.

## 4. Target end-to-end architecture

Recommended logical flow:

```text
Project files / Cooked package
          |
          v
AssetRegistry ---- AssetReferenceResolution
          |                  |
          +------ resolved typed AssetId / revision
                             |
                             v
                 ResourceManagementPipeline
                 | Request / Handle / Lease
                 | Dependency graph
                 | In-flight request deduplication
                 | Priority scheduler + bounded queues
                 | CPU decode / staging
                 | Memory budget + residency policy
                 | GPU upload / destruction queue
                 | State + diagnostics
                             |
                  +----------+-----------+
                  |                      |
                  v                      v
             CPU resource cache     Renderer GPU stores
                  |                      |
                  +----------+-----------+
                             |
                      Runtime consumers
                 (scene, renderer, audio, animation)
```

Offline preparation remains separate:

```text
Source -> AssetImportPipeline -> validated imported data
       -> dependency extraction / metadata
       -> AssetCooking -> versioned platform package
       -> runtime registry + resource requests
```

### Required request lifecycle

Use an explicit state machine rather than a collection of loosely related booleans:

`Unrequested -> Queued -> Loading -> Decoding -> AwaitingUpload -> Resident`

Terminal/side states: `Failed`, `Cancelled`, `EvictPending`, `Evicted`, and `Stale`.

Transitions must be validated. Every asynchronous completion must carry the request generation and project/device epoch that created it. Late completions from cancelled requests, switched projects, or reset graphics devices must be discarded safely.

## 5. Core design contracts

### 5.1 Typed identity and handles
- Use stable asset GUID/ID plus expected asset type; never use a mutable file path as the sole identity.
- Use a typed `ResourceHandle<T>` or equivalent with an invalid/default state, generation validation, and explicit readiness/status query.
- Separate an asset identity from a particular runtime instance and from a GPU object handle.
- A handle must not expose a raw pointer whose lifetime can silently outlive the resource.
- Use RAII leases/references for residency ownership; define whether copies share one lease or acquire another reference.
- Detect stale handles after eviction, reload, project switch, or device reset.

### 5.2 Request deduplication and concurrency
- Coalesce concurrent requests for the same resource key into one in-flight operation.
- Define a complete resource key: asset ID, asset revision/content hash, importer or cooked-data version, target platform/quality variant, and relevant creation settings.
- Requests for the same asset but incompatible variants must not alias.
- Use bounded worker queues and explicit priorities (visible/critical, near-visible, background, prefetch).
- Support cancellation without allowing one consumer to cancel work still required by other consumers.
- Never block the render thread on disk I/O, decoding, network access, or a worker future.

### 5.3 Dependency graph
- Record resource dependencies (for example material -> textures; model -> mesh/material/skeleton; animation -> skeleton).
- Load dependencies in a defined order and propagate failures with a useful dependency chain.
- Detect cycles and malformed manifests.
- Releasing a parent must release only its owned dependency leases; shared dependencies remain resident while any consumer still holds them.
- Support dependency invalidation when a source revision changes.

### 5.4 CPU/GPU lifetime and thread affinity
- CPU parsing/decompression may run on workers when libraries and data ownership permit.
- GPU object creation, upload, and destruction must run on the renderer's designated context-owning thread/queue.
- Use staging payloads and bounded upload budgets per frame; do not upload unbounded data in one frame.
- Use fences/synchronization appropriate to the graphics backend before reclaiming GPU memory still in use.
- Device loss/context recreation must invalidate GPU handles while retaining or reloading recoverable CPU/cooked data.
- Shutdown must stop accepting requests, cancel/finish jobs by policy, drain safe GPU destruction, join workers, then release caches.

### 5.5 Memory budgets and eviction
- Track CPU and GPU bytes separately, by resource class and optionally by project/scene.
- Provide configurable budgets and high/low watermarks; avoid hard-coded universal limits.
- Prefer eviction of unreferenced, least-recently-used or least-useful resources; allow pinning for critical assets.
- Do not evict resources with active leases, in-flight GPU use, or mandatory dependencies.
- Include memory pressure callbacks and a deterministic fallback when the budget cannot be met.
- Expose estimated versus actual GPU allocation where the driver does not provide exact values.

### 5.6 Streaming and progressive quality
- Design streaming as a capability layered on the resource lifecycle, not a separate cache with conflicting ownership.
- Support chunked reads and progressive availability where formats permit: texture mip levels, mesh LODs, audio chunks, and large package segments.
- Prioritize visible/near-camera content; include hysteresis to prevent rapid load/unload thrashing.
- Use cancellation and stale-generation checks for obsolete requests.
- Keep platform capability selection explicit; never claim streaming for formats/backends that only load whole assets.
- Define a fallback when storage, decoder, memory, or GPU upload throughput cannot sustain the requested quality.

### 5.7 Reload, project switching, and hot reload
- Every project change increments a project epoch; requests from an older epoch cannot publish results into the new project.
- Asset revision/content-hash changes invalidate the correct resource and transitive dependents.
- Hot reload should publish a new generation atomically, then retire the old generation only after outstanding leases/fences are safe.
- Preserve a clear distinction between editor hot reload and packaged runtime behavior.

### 5.8 Errors and resilience
- Use structured error codes (not only strings): missing asset, type mismatch, corrupt data, unsupported format, I/O failure, decode failure, out of memory, upload failure, cancellation, stale request, dependency failure, device lost.
- Failed requests must be retryable under a documented policy; do not permanently poison an asset ID after a transient failure.
- Apply bounded retry/backoff only to transient failures.
- Expose a safe placeholder/fallback policy to consumers without silently reporting success.
- Preserve diagnostic context: asset ID, source path (sanitized), revision, stage, dependency chain, platform, and error code.

## 6. Proposed module file layout

Keep all authoritative implementation under this directory. Names below are a recommended decomposition, not a claim that these files already exist.

```text
ResourceManagementPipeline/
  CMakeLists.txt
  README.md
  ARCHITECTURE_FILE_MAP.md
  CHANGELOG.md
  RESOURCE_MANAGEMENT_PIPELINE_ARCHITECTURE_AND_ROADMAP.md
  include/GPlatform/Renderer/
    RuntimeAssetResolver.hpp
    ResourceHandle.hpp
    ResourceRequest.hpp
    ResourceState.hpp
    ResourceLease.hpp
    ResourceDescriptor.hpp
    ResourceManagerRuntime.hpp
    ResourceDependencyGraph.hpp
    ResourceStreamingPolicy.hpp
    ResourceDiagnostics.hpp
  src/
    RuntimeAssetResolver.cpp
    ResourceManagerRuntime.cpp
    ResourceRequestScheduler.cpp
    ResourceDependencyGraph.cpp
    ResourceResidencyTracker.cpp
    ResourceMemoryBudget.cpp
    ResourceStreamingController.cpp
    ResourceGpuUploadQueue.cpp
    ResourceDiagnostics.cpp
  tests/
    ResourceStateMachineTests.cpp
    ResourceRequestDeduplicationTests.cpp
    ResourceLifetimeTests.cpp
    ResourceDependencyTests.cpp
    ResourceEvictionTests.cpp
    ResourceProjectSwitchTests.cpp
    ResourceDeviceResetTests.cpp
    ResourceStreamingTests.cpp
    ResourceFailureRecoveryTests.cpp
    ResourceConcurrencyStressTests.cpp
  docs/
    RESOURCE_STATE_MACHINE.md
    THREADING_AND_OWNERSHIP.md
    MEMORY_BUDGETS_AND_STREAMING.md
    RENDERER_INTEGRATION.md
```

Do not create every proposed file as an empty placeholder. Introduce files only with a real implementation, tests, and build integration. If existing engine conventions require different paths/namespaces, adapt this layout while preserving the contracts and the single authoritative module boundary.

## 7. Public API shape (conceptual contract)

The final API should make ownership and asynchronous behavior explicit. A conceptual surface is:

- `Request<T>(AssetId, RequestOptions) -> ResourceRequest<T>`
- `ResourceRequest<T>::Status()`
- `ResourceRequest<T>::Cancel()`
- `ResourceRequest<T>::TryAcquire() -> ResourceLease<T>`
- `ResourceLease<T>::GetHandle()`
- `IsResident(handle)`, `GetState(handle)`, `GetDiagnostics()`
- `SetMemoryBudget(class, bytes)`, `GetMemoryUsage()`
- `Prefetch(assetId, priority)`
- `Invalidate(assetId, newRevision)`
- `OnProjectChanged(projectEpoch)`
- `OnGraphicsDeviceLost()/OnGraphicsDeviceRestored()`
- `Shutdown()`

This is a design sketch, not a mandate to expose these exact names. The actual API must fit GPlatform's existing C++ conventions, error/result type, allocator strategy, and renderer abstraction. Avoid synchronous convenience methods that can block the render thread.

## 8. Missing implementation and evidence checklist

At the reviewed revision, the following are absent from this module's directory listing and should be treated as required work unless an equivalent, integrated implementation is found elsewhere and formally adopted:

| Priority | Missing item | Why it is required |
|---|---|---|
| P0 | Real public runtime resource API and implementation | No runtime residency coordinator currently exists in this module's own source tree. |
| P0 | Module `CMakeLists.txt` and explicit target integration | The module needs a reproducible build boundary and dependency declarations. |
| P0 | State machine, typed handles, leases, and lifetime rules | Prevents dangling references, double release, and stale async publication. |
| P0 | Renderer/GPU upload and destruction integration | CPU data alone is not a usable renderer resource; context/thread safety is essential. |
| P0 | Unit/integration tests for load, release, failure, and project switch | Validates correctness and ownership invariants. |
| P1 | In-flight request deduplication and priority scheduler | Avoids duplicate I/O/decode and frame stalls. |
| P1 | Dependency graph and failure propagation | Required for composite assets and safe release/invalidation. |
| P1 | CPU/GPU memory accounting and eviction | Prevents unbounded residency and memory pressure crashes. |
| P1 | Project revision/hot-reload and device-reset handling | Required for editor workflows and graphics context recovery. |
| P2 | Progressive streaming for supported resource types | Enables large worlds and constrained devices. |
| P2 | Profiling, telemetry, debug UI hooks, and stress benchmarks | Makes performance observable and regressions measurable. |

Also inspect and record whether existing lower-level `Core::ResourceManager` already provides some of these capabilities. Reuse valid functionality rather than duplicating it; document any adopted contract and ownership transfer.

## 9. Verification plan and acceptance criteria

A feature is not complete merely because a class compiles or a request returns a non-null pointer. Require evidence at each layer.

### Correctness tests
- Multiple simultaneous requests for one resource cause one underlying load.
- Releasing one of multiple leases does not evict a still-referenced resource.
- Releasing the final lease makes the resource eligible for eviction only after GPU use is safe.
- Failed/cancelled/stale requests never become Resident.
- Project switch prevents old-project completion from entering the new project.
- Asset revision change invalidates the resource and required dependents.
- Dependency cycles and missing dependencies fail deterministically.
- Device reset invalidates GPU handles and restores/reloads resources safely.
- Memory budget pressure evicts only eligible resources and reports pinned/budget-exhausted conditions.
- Shutdown is idempotent, joins workers, and leaves no live jobs or unsafe GPU destruction.

### Integration tests
- Registry -> reference resolver -> runtime request -> importer/cooked payload -> renderer resource -> scene consumer.
- Material/texture and model/material dependency lifetime.
- Desktop and Android backend behavior, including context loss/recreation where supported.
- Project open/close and editor asset modification/hot reload.
- Package built by AssetCooking loads through the runtime path without invoking import/cook work in the frame loop.

### Performance tests
Record cold/warm load latency, queue wait, decode time, upload bytes/time per frame, cache hit ratio, deduplication ratio, peak CPU/GPU residency, eviction count, and frame-time impact. Establish budgets from target-device profiling; do not invent universal numeric thresholds in this design document.

### Required evidence in completion reports
For each capability state one of: **Implemented and integrated**, **Implemented but not integrated**, **Partial**, **Planned**, or **Unverified**. Report exact source/tests/build evidence. Do not claim GPU validation, Android/Desktop parity, or runtime behavior unless actually exercised. Never replace missing functionality with empty stubs or fake-success fallbacks.

## 10. Recommended implementation sequence

1. **Repository and dependency audit:** inspect Core::ResourceManager, renderer stores, render-thread dispatch, platform abstractions, build graph, and current consumers. Produce a verified dependency map.
2. **Minimal safe runtime core:** define typed IDs/keys, states, handles, leases, request result/error types, and explicit shutdown semantics.
3. **Synchronous adapter boundary (not synchronous frame loading):** integrate existing registry/import APIs behind an adapter and test a deterministic CPU-only resource path.
4. **Async scheduler and deduplication:** bounded workers, priorities, cancellation, generation/epoch validation, and failure recovery.
5. **Renderer residency bridge:** render-thread GPU upload/destruction queues, fences, device reset, and resource-store integration.
6. **Dependency and revision management:** dependency graph, shared child leases, invalidation, and hot reload.
7. **Memory policy:** CPU/GPU budgets, telemetry, safe eviction, pinning, and pressure behavior.
8. **Streaming:** progressive mip/LOD/chunk delivery and visibility-based prioritization only for supported formats.
9. **Cross-platform hardening:** Desktop + Android tests, context loss, storage constraints, low-memory behavior, and shutdown/restart.
10. **Profiling and production gates:** benchmarks, stress tests, diagnostics, documentation, and measured acceptance thresholds.

Do not jump to streaming or optimization before the lifecycle, ownership, and renderer synchronization contracts are correct.

## 11. Non-negotiable engineering rules

- One authoritative implementation in this directory; no parallel resolver/cache manager elsewhere.
- Respect Level 2 dependency direction and consume neighboring modules through public contracts.
- No circular dependencies between Level 2 systems.
- No disk I/O, decode, or blocking waits on the render thread.
- No GPU object operations without the correct graphics-context ownership.
- No unsafe raw-pointer lifetime contracts.
- No silent fallback that reports a failed resource as successful.
- No arbitrary hard-coded memory budgets without platform profiling/configuration.
- No placeholders, unused classes, or documentation presented as implementation.
- All runtime-visible behavior must have tests and explicit integration points.
- Preserve existing consumers through a documented adapter/migration plan; do not break APIs without updating all callers.

## 12. Final verdict

The module now contains an implemented CPU residency cache, immutable-snapshot loader, variant-aware Mesh -> Material -> Texture dependency graph, and parent-scoped leases. Level 5 consumes these resources through non-blocking resolver polling, while the renderer binds independent GPU texture views by asset ID. The initial 2026-12-16 documentation-only assessment is historical and has been superseded by the source implementation and CMake integration.

The next implementation priorities are to add typed discovery/load adapters for additional resource families, introduce a bounded GPU upload/destruction queue with fence-safe retirement and device-reset recovery, and verify the expanded CPU dependency lifecycle with the registered tests. Build, CTest, and runtime behavior remain unverified until those checks are run.
