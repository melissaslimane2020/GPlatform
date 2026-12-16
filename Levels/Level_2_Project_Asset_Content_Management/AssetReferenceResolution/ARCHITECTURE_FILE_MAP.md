# Asset Reference Resolution — Architecture File Map

| Area | Path | Responsibility |
|---|---|---|
| Public API | `include/GPlatform/Project/AssetReferenceResolver.hpp` | Durable reference model, resolution result/status, resolver API |
| Implementation | `src/AssetReferenceResolver.cpp` | GUID/path/content resolution, path safety, verified recovery and rebinding |
| Tests | `tests/AssetReferenceResolutionTests.cpp` | GUID, legacy path, content recovery, ambiguity, type and traversal coverage |
| Module contract | `README.md` | Ownership, boundaries and dependencies |

The root CMake build registers the implementation and test executable while keeping the module's source, API, tests and documentation inside this directory.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
