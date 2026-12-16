# Transform System — authoritative module

This directory is the sole source of truth for GPlatform spatial transforms.

## Ownership

- Local translation, rotation (Euler radians), and scale data.
- Local transform component lifecycle on ECS entities.
- Local-to-world matrix composition through the entity parent chain.
- Transform lookup, assignment, initialization, and world-space evaluation.
- Transform-specific tests and documentation.

## Layout

- `include/GPlatform/Transform/`: public transform data and system API.
- `src/`: transform matrix composition and ECS integration.
- `tests/`: transform-specific verification.

## Authority boundary

`Scene::World` owns entity identity and parent/child relationships only. It does not define transform data or calculate world matrices. Consumers use `Transform::TransformSystem` as the only transform implementation. No duplicate TransformComponent, WorldTransform, or world-matrix implementation is maintained elsewhere.

## Coordinate conventions

- Translation is stored in parent-local space.
- Rotation is stored as Euler angles in radians, composed X then Y then Z.
- Scale is local and applied per axis.
- Matrices are row-major 4x4 matrices using column-vector point convention.
- World transform is parent-world multiplied by child-local, from root to entity.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
