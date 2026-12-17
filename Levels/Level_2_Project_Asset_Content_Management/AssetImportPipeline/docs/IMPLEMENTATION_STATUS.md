# AssetImportPipeline — Implementation Status

## Implemented and connected

- `AssetPipeline` remains the runtime-facing facade for OBJ, MTL, legacy Assimp mesh import, native GPlatform meshes, and portable STB-backed image decoding.
- `ImportContracts.hpp` defines typed results/diagnostics and caller-configurable per-source, decoded-image, geometry, material, dependency, CIR working-set estimate, elapsed-time, scene-node, animation, bone, morph-target and animation-key limits. The CIR memory limit accounts for estimated converted output allocations, not Assimp's own peak memory.
- `SecureAssetPathResolver` canonicalizes project roots and candidate files, rejects traversal and out-of-root dependencies, follows filesystem links before containment checks, requires regular files, and checks per-source byte limits. Assimp external reads use a resolver-backed IO adapter.
- OBJ, native mesh and legacy Assimp paths enforce geometry bounds and finite-value validation. OBJ MTL references are deferred until the runtime facade has resolved them securely.
- OBJ polygon triangulation uses projected, winding-aware ear clipping rather than fan triangulation. The regression fixture checks area preservation for a concave L-shaped polygon.
- `ImportSession` submits both legacy `MeshAsset` jobs and `CIRDocument` jobs through the same `Core::JobGroup`; both paths expose synchronized progress/results and cooperative `std::stop_token` cancellation without changing the existing MeshAsset API. The operation callback must poll the token; synchronous Assimp parsing itself remains non-interruptible.
- `CIR.hpp/.cpp` defines a canonical in-memory scene document and a real Assimp conversion path. It preserves node hierarchy/local transforms, material PBR factors and texture references, mesh geometry, inverse-bind matrices, the four strongest normalized bone influences per vertex, morph deltas, and animation translation/rotation/scale keys. This CIR path deliberately does not use Assimp pre-transform.
- `AssetPipeline::ImportCIR` exposes CIR import. `IAssetImporter` and `ImporterRegistry` provide thread-safe registration, extension probing, confidence ordering, capability discovery and dispatch. The built-in Assimp adapter is available through `CreateAssimpCIRImporter`.
- `ContentHash` computes SHA-256 through Windows CNG. `ContentAddressedStore` stores digest-addressed blobs, flushes a unique temporary file, publishes it using a same-volume rename, and verifies the digest when reading cached content.

- `DependencyAwareArtifactStore` now uses the existing Level 2 DependencyExtractorRegistry to recursively discover transitive dependencies. It captures their SHA-256 digests with the handle-pinned reader, stores source/importer-version/dependency/artifact manifests, checks cache freshness, and reports invalidated dependents. It also exposes secure byte reads so imported dependency payloads can be staged as immutable artifacts.
- Multi-artifact publication is atomic at the manifest level: content blobs are immutable and staged first, inputs are revalidated, then a single manifest is atomically replaced as the commit/visibility point. CIR imports now publish `scene.cir` and the exact captured bytes of each transitive external dependency in the same transaction. A failed transaction can leave unreferenced blobs; cache garbage collection is not implemented.
- `SecureAssetFileReader` opens a project-relative file using CreateFileW, verifies the final path on that same handle against the project root, and reads/hashes bytes through that handle. It is used by dependency capture, manifest freshness and transaction input validation.

- `CIRBinarySerializer` now writes deterministic little-endian binary CIR with a magic header and schema version, and validates schema, bounds, references, finite values, hierarchy links, skin weights, morph dimensions and animation key ordering when serializing/deserializing. `CIRImportService` connects `ImporterRegistry`, `DependencyAwareArtifactStore` and `ImportSession`; it stages CIR plus transitive dependency bytes and publishes them through one atomic manifest commit. Dependency-change notifications can now call `ScheduleReimportsForChangedDependency`, which loads the prior manifest and queues a real reimport job through JobSystem; active jobs are deduplicated per asset.

## Still outstanding / partial

- Orphan-blob garbage collection and transaction recovery/rollback journals remain outstanding. Failed transactions can leave unreferenced immutable blobs until collection is implemented.

- The new secure reader closes TOCTOU for its own read/capture operations and is used for dependency hashing and cache validation. The legacy OBJ/native/Assimp import entry points and Assimp external IO adapter still open files by path after resolver checks; handle-backed parser/Assimp streams and complete TOCTOU elimination across every importer remain outstanding.
- The CIR elapsed-time limit is checked after Assimp parsing and between conversion stages; Assimp's own parse call cannot currently be interrupted. The CIR working-set counter estimates converted output allocations and does not cap Assimp's internal peak memory or every temporary influence allocation.
- Legacy parser failures are not all surfaced through detailed typed diagnostics. CIR has structured stage diagnostics for key validation/limit failures, but parser diagnostics and byte/line offsets are not yet normalized for every format.
- The current importer registry probes by extension; content sniffing, importer sandbox isolation, per-format capability refinement, plugin loading/unloading lifecycle and versioned importer settings are not implemented.
- `IImageDecoder` / `ImageDecoderRegistry` and a portable STB adapter are implemented and used by AssetPipeline for file and compressed embedded textures. The adapter supports PNG/JPEG/BMP/TGA/GIF/PSD/HDR/PIC/PNM and emits bounded RGBA8. The overall GPlatformRuntime CMake still has Windows/MSVC-only requirements outside this module; a full non-Windows engine build is not available from the current project configuration.
- The existing synchronous OBJ/Assimp/STB decoders are not yet broken into fine-grained cancellable stages; Assimp parse itself cannot be interrupted.

## Tests and validation

- The registered test source additionally covers deterministic CIR byte output, round-trip decode, corrupt-header rejection, initial CIR artifact publication, texture-change-triggered JobSystem reimport, MTL-change-triggered reimport, dependency blob replacement, and fresh-manifest validation.
- These tests are registered but have not been executed in this work session. No build, CTest, runtime, fuzz, benchmark or cross-platform success is claimed.
- No GitHub Actions/workflows were triggered.
