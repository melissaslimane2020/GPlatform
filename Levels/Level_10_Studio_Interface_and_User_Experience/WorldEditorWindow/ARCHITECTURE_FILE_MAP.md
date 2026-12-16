# World Editor Window — Architecture and File Map

| Concern | Authoritative file |
|---|---|
| Public window API | `include/GPlatform/Editor/WorldEditorWindow.hpp` |
| Window lifecycle, controls, world/entity editing, import/apply, snapshots | `src/WorldEditorWindow.cpp` |
| Build target and dependency declarations | `CMakeLists.txt` |
| Ownership and integration contract | `README.md` |

All implementation and public API files for System 92 belong to this module. Scene, ECS, persistence, and hierarchy facilities are dependencies, not part of this system's implementation.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 10 may depend on systems in Level 10 and all lower levels (Levels 1 through 9). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
