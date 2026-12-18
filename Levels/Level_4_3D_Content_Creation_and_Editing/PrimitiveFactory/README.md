# Primitive Factory — System 38

PrimitiveFactory owns procedural primitive mesh generation and its configurable creation interface.

## Public API

- include/GPlatform/Modeling/Geometry/PrimitiveFactory.hpp exposes PrimitiveType and PrimitiveSettings for Cube, Plane, Circle, UV Sphere, Cylinder, Cone, Torus, and Capsule.
- Mesh.hpp retains the existing PrimitiveFactory::{Cube, Plane, ...} entry points and declares Validate and TryCreate for settings-based generation.
- src/PrimitiveFactory.cpp validates type-specific dimensions and tessellation limits, generates the selected mesh, and only replaces the output mesh after successful validation and generation.
- tests/PrimitiveFactorySystemTests.cpp exercises every primitive, configurable tessellation/dimensions, mesh validity, invalid values, and failure atomicity.
- CMakeLists.txt exports and installs GPlatform::PrimitiveFactory and registers GPlatform.PrimitiveFactory with CTest.

## Settings and failure contract

PrimitiveSettings selects a primitive type and supplies type-specific dimensions and tessellation. Validation rejects non-finite or non-positive dimensions, negative capsule cylinder height, invalid torus radii, and out-of-range counts. Segment counts are 3..512, sphere rings 2..256, and capsule hemisphere rings 2..128. TryCreate returns false with a diagnostic for invalid settings and leaves the caller's existing output unchanged.

## Dependencies and compatibility

The factory depends on GPlatform::GeometryCore for the shared Mesh model. GeometryCore has no dependency on PrimitiveFactory. Existing static generation entry points remain source-compatible. The editor viewport is a client, not an owner of duplicate generation. A registered test is not evidence that it has been run; verification status must reflect actual execution.
