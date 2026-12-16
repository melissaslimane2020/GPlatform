# World Editor Window — Architecture and File Map

| Concern | Authoritative file |
|---|---|
| Public window API | `include/GPlatform/Editor/WorldEditorWindow.hpp` |
| Window lifecycle, controls, world/entity editing, import/apply, snapshots | `src/WorldEditorWindow.cpp` |
| Build target and dependency declarations | `CMakeLists.txt` |
| Ownership and integration contract | `README.md` |

All implementation and public API files for System 92 belong to this module. Scene, ECS, persistence, and hierarchy facilities are dependencies, not part of this system's implementation.
