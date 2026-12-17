# GPlatform Asset Import Pipeline

The Asset Import Pipeline is the single authoritative implementation for converting supported source assets into runtime-consumable mesh, material, and texture data.

## Public API

- Public header: `include/GPlatform/Project/AssetPipeline.hpp`
- Implementation: `src/AssetPipeline.cpp`
- Namespace: `GPlatform::Project`
- Main type: `AssetPipeline`

## Responsibilities

- Load registered model, native mesh, material, and texture assets through the shared resource manager.
- Import Wavefront OBJ geometry, including position/texture-coordinate/normal indices and material ranges. Concave face polygons are triangulated with projected ear clipping rather than triangle-fan splitting.
- Parse Wavefront MTL material libraries, diffuse color, opacity/transparency, and diffuse texture references.
- Decode image files and compressed embedded textures to bounded RGBA8 through the portable STB image-decoder adapter.
- Import interchange formats supported by Assimp, including FBX, glTF, and GLB when enabled by the installed Assimp build.
- Convert native GPlatform mesh data into the runtime mesh representation.
- Decode embedded textures supplied by Assimp and preserve material associations.

## Data flow

1. The Asset Registry provides the authoritative asset identity and metadata lookup.
2. AssetPipeline resolves the registered relative path under the project root.
3. The resource manager caches the imported runtime asset by source path.
4. Model dispatch selects native mesh, OBJ, or Assimp interchange import.
5. OBJ material references resolve through MTL libraries; texture references are resolved against registered texture assets.
6. Imported vertices, indices, material ranges, materials, and texture pixels are returned as runtime asset structures.

## Security and diagnostics contract

- Runtime-facing model, texture, and material loads canonicalize the project root and reject source paths that are absolute, rooted, URI-based, or contain parent traversal.
- OBJ, MTL and image source bytes are read through SecureAssetFileReader using a pinned Win32 handle; the final path from that handle must remain beneath the reader root. Assimp legacy and CIR paths use custom IOSystem adapters that expose handle-read bytes as memory streams, including external glTF/FBX buffers and images.
- Source file size is checked before handing a path to the decoder. Defaults are 512 MiB per source, 256 MiB per decoded image, 16384 pixels per image axis, 10 million geometry vertices, 30 million indices, 4096 materials, and 16384 referenced dependencies. Callers can lower these budgets through ImportLimits; cached texture and embedded-image results are rechecked against the caller's limits.
- LoadModelWithDiagnostics returns a typed ImportResult with stable diagnostic stage/error codes instead of requiring callers to infer every failure from a null pointer. LoadModel, LoadTexture, LoadMaterial, and the OBJ/Assimp/native/image readers accept the same ImportLimits contract.
- The low-level static format readers remain decoder primitives; untrusted project content should enter through the AssetPipeline facade.

`AssetImport/ImportSession.hpp/.cpp` also provides a real JobSystem-backed session: queued work is submitted through `Core::JobGroup`, exposes synchronized progress snapshots and typed results, and propagates cooperative cancellation through `std::stop_token`. Import operations must poll the supplied token at their own stage boundaries for prompt cancellation.

OBJ polygon triangulation uses Newell-normal projection and ear clipping, preserves polygon winding, tests candidate ears against remaining vertices, removes collinear ring vertices, and rejects degenerate rings instead of silently producing fan triangles.

The handle-backed read path prevents a path replacement after validation from redirecting the bytes consumed by OBJ, MTL, image and Assimp readers. Path resolution and handle-final-path checks remain separate safeguards; native mesh deserialization and unrelated third-party readers retain their own path-based contracts.

## Shared dependencies

The pipeline consumes, but does not own or duplicate:

- Asset Registry: asset identity, type and path lookup.
- Core ResourceManager: shared resource caching and lifetime.
- Modeling MeshSerializer: native GPlatform mesh decoding.
- Assimp: interchange model decoding.
- Windows Imaging Component: image decoding.

## Ownership rule

All Asset Import Pipeline implementation, public API, import-specific tests, and module documentation belong in this directory. Other modules may call its public API but must not maintain competing OBJ, MTL, Assimp, or texture import implementations.

Project packaging/cooking is owned by ProjectManagement and is not part of this import pipeline.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.


## CIR, importer registry and content-addressed blobs

- `AssetImport/CIR.hpp` defines a versioned canonical in-memory document with scene nodes/transforms, PBR material channels, mesh geometry, four normalized skin influences per vertex, inverse-bind bone matrices, morph deltas, and animation channels.
- `CIRInterchangeImporter::ImportAssimp` converts Assimp scene output without pre-transforming the hierarchy. It preserves source mesh indices, node parent/child links, local transforms, material factors/texture references, skin weights, morph deltas and animation keys. It applies aggregate geometry, node, animation, morph/bone, memory-estimate and elapsed-time checks.
- `AssetPipeline::ImportCIR` exposes that conversion through the asset pipeline. `ImporterRegistry` provides thread-safe registration, extension probing, ordered importer selection, capability discovery and dispatch; the built-in Assimp adapter is created by `CreateAssimpCIRImporter`.
- `ContentAddressedStore` computes SHA-256 with Windows CNG, writes blobs under their digest, flushes a unique temporary file and publishes with a same-volume atomic rename, and verifies the digest again on reads.

`CIRBinarySerializer` writes deterministic little-endian CIR payloads with a magic signature and schema version, and rejects unsupported schemas, truncated payloads, oversized allocations, invalid references, non-finite attributes, malformed skin weights, morph dimensions, and non-monotonic animation keys. `ImportSession` supports both MeshAsset and CIR results using the same JobSystem cancellation/progress contract. `CIRImportService` joins the importer registry, dependency-aware store and session: it imports CIR, captures transitive dependency bytes, serializes the scene, stages `scene.cir` plus dependency artifacts, then publishes all artifact references through one atomic manifest replacement. `ScheduleReimportsForChangedDependency` reads affected manifests and queues real per-asset reimport jobs; duplicate active jobs are coalesced. CollectGarbage marks artifact hashes referenced by every valid manifest and deletes only unreferenced .blob files; it fails closed if any manifest cannot be validated. Assimp cancellation uses its progress callback where the selected format importer reports progress, then remains checked between conversion stages. The CIR working-set counter estimates the converted representation, not Assimp's internal peak allocation.

## Dependency-aware artifact cache and image decoder adapters

- `DependencyAwareArtifactStore` uses the existing Level 2 `DependencyExtractorRegistry` to recursively discover OBJ/MTL, glTF/GLB and other registered asset references. Every discovered dependency is then captured and SHA-256 hashed through `SecureAssetFileReader`.
- Import manifests persist asset ID, importer ID/version, source digest, transitive dependency paths/digests, and named artifact digests. `IsFresh` rechecks source and dependency hashes and verifies the stored artifact blobs. `FindInvalidatedDependents` reports assets whose source or transitive dependency changed.
- `Commit` writes immutable content-addressed blobs first, revalidates all source/dependency digests, then atomically replaces one manifest file. That single manifest rename is the visibility point for the entire artifact set: readers see the old complete set or the new complete set, never a partially updated manifest. Failed commits may leave unreferenced immutable blobs; garbage collection is not yet implemented.
- `SecureAssetFileReader` opens project files with a Win32 read handle, obtains the final path from that same handle, checks it against the project root, and reads/hashes from the pinned handle. This closes the path-swap window for these capture/read operations.
- `IImageDecoder` and `ImageDecoderRegistry` provide a platform-neutral decoder contract and capability discovery. The built-in portable STB adapter decodes PNG, JPEG, BMP, TGA, GIF, PSD, HDR, PIC and PNM inputs to bounded RGBA8. AssetPipeline file and embedded texture decoding now go through this registry.
- The STB dependency is declared in `vcpkg.json`; CMake locates its public header and compiles the portable adapter. The project’s overall runtime CMake still contains Windows/MSVC-only platform requirements outside this image-decoder module.
