# GPlatform Asset Import Pipeline

The Asset Import Pipeline is the single authoritative implementation for converting supported source assets into runtime-consumable mesh, material, and texture data.

## Public API

- Public header: `include/GPlatform/Project/AssetPipeline.hpp`
- Implementation: `src/AssetPipeline.cpp`
- Namespace: `GPlatform::Project`
- Main type: `AssetPipeline`

## Responsibilities

- Load registered model, native mesh, material, and texture assets through the shared resource manager.
- Import Wavefront OBJ geometry, including position/texture-coordinate/normal indices and material ranges.
- Parse Wavefront MTL material libraries, diffuse color, opacity/transparency, and diffuse texture references.
- Decode image files to RGBA8 using Windows Imaging Component (WIC).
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
