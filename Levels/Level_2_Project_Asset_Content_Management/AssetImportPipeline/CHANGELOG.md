# Changelog

## 2026-12-16

- Established `AssetImportPipeline/` as the sole authoritative module directory.
- Relocated the existing AssetPipeline public header and implementation from ProjectManagement without changing the API or namespace.
- Updated runtime build registration and corrected the Asset Registry source/include paths after its prior centralization.
- Documented OBJ, MTL, Assimp, native mesh, image decoding, and ownership boundaries.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
