# Asset Reference Resolution — Architecture File Map

| Area | Path | Responsibility |
|---|---|---|
| Public API | `include/GPlatform/Project/AssetReferenceResolver.hpp` | Durable reference model, resolution result/status, resolver API |
| Implementation | `src/AssetReferenceResolver.cpp` | GUID/path/content resolution, path safety, verified recovery and rebinding |
| Tests | `tests/AssetReferenceResolutionTests.cpp` | GUID, legacy path, content recovery, ambiguity, type and traversal coverage |
| Module contract | `README.md` | Ownership, boundaries and dependencies |

The root CMake build registers the implementation and test executable while keeping the module's source, API, tests and documentation inside this directory.
