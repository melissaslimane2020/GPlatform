# Changelog

## 2026-12-16

- Established `AssetImportPipeline/` as the sole authoritative module directory.
- Relocated the existing AssetPipeline public header and implementation from ProjectManagement without changing the API or namespace.
- Updated runtime build registration and corrected the Asset Registry source/include paths after its prior centralization.
- Documented OBJ, MTL, Assimp, native mesh, image decoding, and ownership boundaries.

## 2026-12-17

- Added concrete ImportLimits, stable import diagnostic codes/stages, and typed ImportResult storage.
- Added SecureAssetPathResolver with canonical-root containment, traversal/absolute/URI rejection, symlink-aware dependency containment, regular-file checks, and per-source size enforcement.
- Connected sandbox resolution to runtime model, texture, material, MTL, and referenced texture loading paths.
- Added LoadModelWithDiagnostics and caller-configurable source-byte, decoded-image-byte, image-dimension, vertex, index, material, and dependency-count budgets; cached texture and embedded-image data are revalidated against requested limits. OBJ/native/Assimp paths reject non-finite geometry values and invalid native mesh face indices.
- Removed unchecked MTL file reads from OBJ parsing; the runtime facade now resolves MTL and texture dependencies before parsing/opening them. Added an Assimp custom IOSystem adapter to sandbox external interchange buffers and images. Added a glTF external-buffer traversal regression fixture and OBJ/MTL budget assertions to the registered test target.
- Build and tests have not been executed; this commit records source implementation and test registration, not verified runtime behavior.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.

- Replaced OBJ triangle-fan splitting with winding-aware ear clipping for concave polygons, including degenerate/collinear handling and a concave-area regression test.
- Added JobSystem-backed ImportSession with synchronized progress, typed completion results, exception-to-diagnostic conversion, and cooperative stop-token cancellation; registered it in GPlatformRuntime and added completion/cancellation tests.
- Tests are registered but remain unexecuted; no build or runtime success is claimed.

- Added CIR schema and Assimp conversion for scene hierarchy, PBR material factors/texture references, mesh geometry, skinning influences/inverse-bind matrices, morph target deltas and animation channels; exposed through AssetPipeline::ImportCIR.
- Added thread-safe IAssetImporter/ImporterRegistry registration, extension probing, capability discovery and dispatch with an Assimp CIR adapter.
- Added SHA-256 content-addressed blob storage using Windows CNG, atomic same-volume temporary-file publication, and hash-verified reads.
- Added CIR aggregate conversion budgets for memory estimates, elapsed-time checkpoints and scene/animation/skin/morph complexity. Assimp parsing itself remains non-interruptible and its internal peak memory is not included in the estimate.
- Persistent dependency graph/invalidation, serialized CIR cache artifacts and multi-artifact transactions remain outstanding. Build/tests have not been run.

## 2026-12-17 — CIR and import infrastructure tranche

- Added the CIR schema and Assimp converter, preserving scene hierarchy, local transforms, PBR factors/texture references, mesh geometry, skin weights/inverse bind, morph deltas and animation channels; exposed it through `AssetPipeline::ImportCIR`.
- Added a thread-safe `IAssetImporter` / `ImporterRegistry` implementation with extension probing, confidence ordering, capability discovery and dispatch, including a built-in Assimp CIR adapter.
- Added Windows CNG SHA-256 and a content-addressed blob store with atomic temporary-file publication and hash-verified reads.
- Added per-import CIR time checkpoints and estimated output-memory/scene complexity limits.
- Registered the new sources and extended tests for registry behavior and SHA-256 blob round-tripping. Tests remain unexecuted; no build/runtime validation is claimed.
- Still outstanding: serialized artifact cache and dependency invalidation/reimport, multi-artifact atomic transactions, handle-pinned TOCTOU defense, full stage diagnostics, non-Windows image decoders, and fine-grained parser cancellation.

## 2026-12-17 — Dependency-aware cache, atomic artifact manifests and portable image decoding

- Added `SecureAssetFileReader`: opens project files using pinned Win32 handles, verifies the final handle path remains within the project root, and reads/hashes the bytes from that handle.
- Added `DependencyAwareArtifactStore`: reuses the existing Level 2 DependencyExtractorRegistry for transitive dependency discovery; stores source/importer/dependency/artifact manifests; verifies cache freshness; reports invalidated source/dependent assets.
- Added multi-artifact publication using immutable content-addressed blobs plus a single atomically replaced manifest as the commit point. Failed publication can leave unreferenced blobs; garbage collection remains outstanding.
- Added `IImageDecoder`, `ImageDecoderRegistry` and a portable STB decoder; refactored AssetPipeline file and compressed embedded texture decoding to use the adapter. Added the STB vcpkg dependency and public-header installation.
- Tests were extended for handle-pinned reads, transitive OBJ/MTL/texture dependencies, invalidation, atomic artifact manifest reads, and bounded portable PNM decoding. They are registered but have not been run.
- Remaining: automatic reimport scheduling, blob GC, handle-backed streams for legacy OBJ/native/Assimp parsing (including Assimp external files), and a full non-Windows GPlatformRuntime build configuration.

## 2026-12-17 — CIR serialization and automatic dependency reimport

- Added deterministic little-endian CIRBinarySerializer with magic/version header, bounded decoding, schema compatibility checks, and validation of hierarchy, mesh references, finite attributes, skin weights, morph-target dimensions and animation key ordering.
- Extended ImportSession with CIR result operations while preserving the existing MeshAsset operation and result API; both use the same JobGroup, progress reporting and cooperative cancellation.
- Added CIRImportService to connect ImporterRegistry, DependencyAwareArtifactStore and ImportSession. Successful imports serialize CIR and stage both scene.cir and exact transitive dependency bytes before one atomic manifest publication.
- Added dependency-change scheduling: changed source/dependency paths resolve invalidated manifests and queue real JobSystem reimports, with active jobs deduplicated per asset.
- Extended integration coverage for deterministic CIR round trips, corrupted payload rejection, texture and MTL edits, automatic reimport, dependency artifact hash replacement and fresh manifest verification.
- The new tests are registered but have not been executed; no compile, runtime or CTest success is claimed. No GitHub Actions/workflows were triggered.

## 2026-12-17 — Secure readers, cancellation, watcher and blob GC

- Added manifest-rooted orphan blob collection. It marks artifact hashes from every validated manifest, deletes only unreferenced blob files, serializes collection against blob writes, and aborts without deletion when a manifest cannot be validated.
- Routed OBJ, MTL and image source reads through pinned SecureAssetFileReader handles. Replaced path-backed Assimp IO streams in both legacy mesh import and CIR import with memory streams populated from securely opened handles, including external interchange dependencies.
- Added cancellation-aware importer dispatch while retaining the existing importer interface. CIR, legacy MeshAsset and Assimp dependency-scan imports now accept the session stop token, pass it to Assimp progress handlers, and poll cancellation during dependency/scene conversion. Cancellation responsiveness during parsing depends on progress callbacks from the selected Assimp format importer.
- Added independent recursive AssetImportFileWatcher using native Windows filesystem notifications, cache-directory exclusion, event settling, shutdown/restart handling and overflow full-rescan signaling. Integrated it with CIRImportService::StartWatching / StopWatching so file changes invoke actual dependency invalidation and JobSystem reimport.
- Added integration assertions for live-versus-orphan blob collection and filesystem-watcher-triggered CIR reimport.
- The new and existing tests are registered but have not been executed in this work session. No build, CTest, runtime, or visual validation is claimed. No GitHub Actions/workflows were triggered.
