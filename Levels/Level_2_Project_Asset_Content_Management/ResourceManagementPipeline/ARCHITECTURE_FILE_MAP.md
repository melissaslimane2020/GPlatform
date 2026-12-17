# Resource Management Pipeline — File Map

Authoritative directory: `Levels/Level_2_Project_Asset_Content_Management/ResourceManagementPipeline/`

| File | Responsibility | Status at 2026-12-16 |
|---|---|---|
| `README.md` | Module purpose, ownership boundaries, current status | Present |
| `ARCHITECTURE_FILE_MAP.md` | Canonical file map | Present |
| `CHANGELOG.md` | Module history | Present |
| `RESOURCE_MANAGEMENT_PIPELINE_ARCHITECTURE_AND_ROADMAP.md` | Audit, target architecture, missing implementation, testing and delivery roadmap | Present |
| `include/GPlatform/Renderer/ResourceRuntimeCache.hpp` | CPU residency request, key, state, lease, error and cache API | Implemented; GPU integration pending |
| `src/ResourceRuntimeCache.cpp` | Bounded priority worker scheduler, request deduplication, epoch invalidation and CPU budget eviction | Implemented; not yet adopted by Level 5 runtime renderer |
| `../src/CMakeLists.txt` | Integrates cache source into `GPlatformRuntime` and registers focused tests | Updated |
| `tests/ResourceRuntimeCacheTests.cpp` | Deduplication, lease lifetime, project epoch and shutdown tests | Added; execution unverified |

The Asset Registry, Asset Import Pipeline, Asset Reference Resolution, Async Media Processing, and Asset Cooking modules remain separate upstream services with their own authoritative directories. They are dependencies, not alternate runtime residency managers.

## Architecture and placement rules

- Level 2 may depend on systems in Level 2 and all lower levels. No level may depend on a higher level.
- Same-level dependencies must use documented public contracts and remain acyclic.
- Changes to this module's public contracts may affect higher-level consumers; document compatibility and migration.
- Lower levels must never acquire dependencies on this module.
- Keep one authoritative implementation under this directory; do not create parallel copies.
- Distinguish implemented, integrated, partial, planned, and unverified work.
