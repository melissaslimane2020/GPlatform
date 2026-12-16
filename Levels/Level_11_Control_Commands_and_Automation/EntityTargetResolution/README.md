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
