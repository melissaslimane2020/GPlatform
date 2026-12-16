# Runtime Plugin Architecture (System 54)

This directory is the single authoritative home for GPlatform's runtime plugin architecture.

## Ownership

All runtime-plugin implementation, ABI contracts, DLL loading, dependency and version checks, capability authorization, lifecycle management, hot reload, security boundaries, and their tests are owned here. No parallel implementation is to be maintained elsewhere in the repository.

## Host integrations

- `GPlatform/`: the GPlatform runtime C ABI contract and its scheduler/event-bus integration.
- `StandaloneEngine/`: the standalone Engine host's dynamic-library, ABI, registry, security, lifecycle, and hot-reload implementation and its dedicated test plugins.

These are host-specific integrations of this one architecture module, not independent system owners.

## Required guarantees

- Validate plugin ABI and engine API versions before activation.
- Validate identifiers, semantic versions, dependencies, and dependency ordering.
- Grant only explicitly allowed capabilities; reject unknown or ungranted capability bits.
- Keep DLL boundaries C-compatible and prevent C++ ownership types from crossing the ABI.
- Load, unload, and reload only at runtime safe points.
- Quiesce callbacks before releasing a module; isolate faults and clean up registrations.
- Reject incompatible replacements and preserve the prior working plugin when reload fails where supported.
- Keep plugin tests and test DLLs inside this module.

## Build integration

The repository's root and standalone-engine CMake files reference this module directly. The build configuration was updated as part of the relocation; no build or test workflow was started by this migration.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
