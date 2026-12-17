# Changelog

## 2026-12-16
- Added `RESOURCE_MANAGEMENT_PIPELINE_ARCHITECTURE_AND_ROADMAP.md` with the current-state audit, ownership boundaries, target runtime architecture, missing implementation inventory, verification criteria, and phased production roadmap.
- Corrected README and file map to distinguish the documented target API from implementation files that are not yet present in this module.
- Confirmed the module remains the sole canonical home for runtime resource residency coordination.
- No runtime source code or build integration was added in this documentation-only change.

## Previous history
- Centralized runtime asset resolution and renderer residency synchronization under ResourceManagementPipeline.
- Removed the previous root-level include/source locations.
- Updated the runtime renderer build source and include paths.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.


## 2026-12-17

- Added the first implemented CPU runtime residency core: typed resource keys/states/errors, bounded priority worker queue, in-flight deduplication, shared-future requests, RAII leases, project-epoch invalidation, retryable failures, CPU budget accounting, and safe eviction of unleased payloads.
- Integrated the implementation source into `GPlatformRuntime` and registered a focused lifecycle test executable under `GPLATFORM_BUILD_TESTS`.
- GPU upload/destruction, renderer adoption, dependency graph, per-consumer cancellation, streaming, and cross-platform device-reset handling remain unimplemented.
- The new tests were added but have not been compiled or executed in this implementation pass.
