# Asset Import Pipeline — Architecture and File Map

## Authority boundary

`Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/` is the only authoritative source directory for asset import and conversion into runtime-consumable data.

## Files

| Path | Responsibility |
|---|---|
| `include/GPlatform/Project/AssetPipeline.hpp` | Runtime asset structures and AssetPipeline public API |
| `src/AssetPipeline.cpp` | OBJ, MTL, Assimp interchange, native mesh, and WIC image import implementations |
| `README.md` | Scope, supported formats, data flow, and ownership |
| `ARCHITECTURE_FILE_MAP.md` | Module boundary and file ownership |
| `CHANGELOG.md` | Migration history |

## Import boundaries

- Asset Registry owns GUID identity, asset type classification, metadata, and path lookup.
- Asset Import Pipeline owns parsing/decoding and conversion to runtime MeshAsset, MaterialDefinition, MaterialLibrary, and TextureAsset values.
- ProjectManagement owns project lifecycle, media-library workflows, and package cooking/export; it does not own model or image import implementations.
- Core ResourceManager owns resource caching and lifetime, not format-specific import logic.

## Build integration

The repository-level CMake orchestration compiles `src/AssetPipeline.cpp` into `GPlatformRuntime` and exposes this module's `include` directory. The CMake reference is integration metadata, not a second implementation.

## Migration rule

No Asset Import Pipeline implementation or public API may be added back under ProjectManagement, root `include/` or `src/`, or another Level. Future import-specific tests and format adapters belong here.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
