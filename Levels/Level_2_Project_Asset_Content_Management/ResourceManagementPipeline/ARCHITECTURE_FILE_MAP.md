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
