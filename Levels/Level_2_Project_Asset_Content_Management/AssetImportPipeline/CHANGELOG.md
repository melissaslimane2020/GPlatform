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
