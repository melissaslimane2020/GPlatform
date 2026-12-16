# Asset Cooking — Architecture / File Map

| File | Responsibility |
|---|---|
| `include/GPlatform/Project/AssetCooker.hpp` | Public API: cook options, package cooking, extraction |
| `src/AssetCooker.cpp` | Package format, file collection, validation, hashing, serialization and extraction |
| `tools/CookerMain.cpp` | `GPlatformCooker cook` / `extract` CLI |

All implementation-owned files are under `Levels/Level_2_Project_Asset_Content_Management/AssetCooking`.

Build integration is referenced by `src/CMakeLists.txt`. External project-manifest, scene, timeline, and Windows cryptography facilities are dependencies, not alternate Asset Cooking implementations.
