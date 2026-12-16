# Resource Management Pipeline — File Map

Authoritative directory: `Levels/Level_2_Project_Asset_Content_Management/ResourceManagementPipeline/`

| File | Responsibility |
|---|---|
| `include/GPlatform/Renderer/RuntimeAssetResolver.hpp` | Public runtime resource residency API |
| `src/RuntimeAssetResolver.cpp` | GUID discovery, reuse, invalidation, and release |
| `README.md` | Ownership and runtime flow |
| `ARCHITECTURE_FILE_MAP.md` | Authoritative file map |
| `CHANGELOG.md` | Migration history |

The Asset Registry and Asset Import Pipeline remain separate upstream services with their own authoritative directories. They are dependencies, not alternate runtime residency managers.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
