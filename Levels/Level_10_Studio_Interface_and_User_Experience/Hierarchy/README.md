# World Hierarchy — authoritative module

This directory is the single source of truth for GPlatform's World Hierarchy system.

## Ownership

The module owns:
- The public `WorldHierarchyManager` API over the authoritative ECS World parent/child indices.
- Parent/child queries, root enumeration, ancestor and descendant traversal, ancestry checks, and hierarchy depth.
- Reparenting, detaching, sibling ordering, subtree enable/disable, effective enabled-state evaluation, and subtree destruction operations.
- Structural validation of parent/child symmetry, duplicate and dangling links, cycles, and root reachability.
- The hierarchy system's focused tests and complete system documentation.

## Layout

- `include/GPlatform/Scene/WorldHierarchyManager.hpp`: public hierarchy API.
- `tests/WorldHierarchyManagerTests.cpp`: focused hierarchy tests.

## Authority and integration

`World` in the Level 3 `ECSWorld/` module remains the only owner of entity identity and the canonical parent/child indices. `WorldHierarchyManager` is the sole hierarchy-system API and operates directly on that state; it does not keep a competing graph or duplicate hierarchy data.

Hierarchy parentage is distinct from typed ownership, dependency, and reference edges managed by `EntityRelationshipManager`. Those relationships remain owned by `ECSWorld/` and are not alternate hierarchy implementations.

Transform inheritance consumes the canonical parent chain through the World API. Transform component storage and transform evaluation remain owned by `TransformSystem/` and `ECSWorld/` according to their existing boundaries.

## Runtime behavior

- Parent ID `0` detaches an entity.
- Invalid entity IDs, self-parenting, stale handles, and cycles are rejected by the underlying World operation.
- Traversal is deterministic with respect to the World child order.
- Effective enabled state requires the entity and every ancestor to be enabled.
- Subtree destruction delegates to World lifecycle handling, preserving generation-checked handle invalidation.
- Validation checks both directions of the parent/child index, duplicate/dangling links, cycles, and reachability from roots.

## Verification

The focused test covers nested parentage, cycle rejection, reparenting, sibling ordering, traversal, roots, ancestry, depth, inherited enabled state, detach, subtree destruction, stale handles, and graph validation.

The root CMake test registration points to this module's test file. This module declaration does not claim a successful build or test run.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 10 may depend on systems in Level 10 and all lower levels (Levels 1 through 9). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
