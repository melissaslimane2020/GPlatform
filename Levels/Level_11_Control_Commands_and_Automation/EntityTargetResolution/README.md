# System 100 — Entity Target Resolution

## Sole authority

This directory is the only authoritative home for GPlatform's command entity-target resolution system.

- Public contract: `include/GPlatform/Scene/EntityTargetResolver.hpp`
- Contract and integration tests: `tests/EntityTargetResolutionTests.cpp`
- Build/test registration: this directory's `CMakeLists.txt`

No implementation or test copy is maintained in ECSWorld or another level.

## Responsibility

Resolve exactly one intended, live scene entity for a command and reject requests that cannot be resolved safely.

Supported selectors:
- Explicit entity ID.
- Exact entity name, case-insensitive for ASCII characters.
- Explicit generation/world-aware entity handle.
- Explicit current selection handle.

The resolver rejects conflicting selectors, missing targets, ambiguous names, invalid IDs, stale handles, and handles that are no longer alive in the queried World. An explicit selector never falls back silently to the current selection.

## Ownership boundary

Level 11 owns command-target selection semantics, query/result contracts, ambiguity handling, and resolution policy.

Level 3 ECSWorld continues to own entity IDs, handles, entity storage, lookup, lifecycle, and liveness checks. This module consumes those APIs and does not duplicate ECS identity or entity storage.

## Integration

The Scene Manager command processor consumes this public contract through the Level 11 module include directory. Scene command execution resolves the target before any scene mutation and reports resolution failures as rejected commands.

## Verification

When `GPLATFORM_BUILD_TESTS=ON`, the module registers `GPlatform.EntityTargetResolution`. The tests cover ID, name, explicit selection, ambiguous names, conflicting selectors, stale handles, missing entities, successful command integration, and rejection without scene mutation.

Tests are registered but are not claimed to have been built or executed unless a supported local build actually runs them.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 11 may depend on systems in Level 11 and all lower levels (Levels 1 through 10). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
