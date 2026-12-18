# Entity Relationship Manager — authoritative module

This directory is the single authoritative home for GPlatform's typed entity-to-entity relationship graph manager.

## Ownership

The module owns:
- Typed relationships: references, ownership, and dependencies.
- Endpoint and entity-liveness validation before graph mutation, using generation-aware handles so direct deletion and ID reuse cannot resurrect stale edges.
- Duplicate-edge prevention and relationship removal.
- Incoming/outgoing relationship queries and owner/owned-entity queries.
- Cycle prevention for ownership and dependency graphs.
- Deterministic dependency ordering with prerequisites before dependents.
- Explicit child-first destruction of owned subtrees and cleanup of all touching edges.
- Relationship-manager unit tests and its public API.

## Layout

- `include/GPlatform/Scene/`: public relationship-manager API.
- `tests/`: relationship-manager tests.
- The implementation is header-only; there is no duplicate compiled implementation.

## Dependency boundary

The manager consumes the authoritative `ECSWorld/` API for entity identity, lookup, liveness, and destruction. ECSWorld does not own or redefine relationship graph behavior. Other modules may consume this module through its public header, but must not maintain a second implementation.

## Authority rule

All relationship-manager implementation, tests, and module documentation belong here. This module is the sole source of truth for entity relationship management in GPlatform.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
