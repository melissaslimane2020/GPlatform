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
