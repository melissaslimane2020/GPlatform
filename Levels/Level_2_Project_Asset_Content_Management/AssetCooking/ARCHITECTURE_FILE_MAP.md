# Asset Cooking — Architecture / File Map

| File | Responsibility |
|---|---|
| `include/GPlatform/Project/AssetCooker.hpp` | Public API: cook options, package cooking, extraction |
| `src/AssetCooker.cpp` | Package format, file collection, validation, hashing, serialization and extraction |
| `tools/CookerMain.cpp` | `GPlatformCooker cook` / `extract` CLI |

All implementation-owned files are under `Levels/Level_2_Project_Asset_Content_Management/AssetCooking`.

Build integration is referenced by `src/CMakeLists.txt`. External project-manifest, scene, timeline, and Windows cryptography facilities are dependencies, not alternate Asset Cooking implementations.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
