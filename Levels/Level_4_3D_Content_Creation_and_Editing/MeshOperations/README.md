# Mesh Operations — System 40

This directory is the sole authoritative home of GPlatform polygon mesh operations. The implementation, public API, dedicated tests, build target, and documentation live here. No Mesh Operations source or public header is retained in MeshEditing/GeometryCore or another module.

## Operations
- Extrude: creates offset face vertices, side walls, and a cap for selected faces.
- Inset: creates an inner face and surrounding boundary faces for selected faces.
- Bevel: chamfers selected manifold edges on supported quad topology; unsupported neighborhoods are rejected without changing the mesh.
- Loop Cut: splits selected quad faces at a configurable interpolation factor.

Operations mutate the shared GPlatform::Modeling::Mesh representation supplied by the GeometryCore owner, rebuild topology and normals, validate the result, and restore the pre-operation mesh if post-edit validation fails.

## Ownership
The sole authoritative module path is Levels/Level_4_3D_Content_Creation_and_Editing/MeshOperations/.
The shared mesh data model remains owned by MeshEditing/GeometryCore. This module consumes that model through GPlatform::PrimitiveFactory and does not duplicate mesh storage or topology infrastructure.

## Build and tests
The module exports GPlatform::MeshOperations and registers GPlatform.MeshOperations when GPLATFORM_BUILD_TESTS=ON.

This migration does not claim that builds, tests, runtime integration, or visual validation were executed. No GitHub Actions workflow is started by this change.
