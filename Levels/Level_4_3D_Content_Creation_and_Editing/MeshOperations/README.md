# Mesh Operations — System 40

This directory is the sole authoritative home of GPlatform polygon mesh operations. The implementation, public API, dedicated tests, build target, and documentation live here.

## Implemented operations

- Extrude: creates offset face vertices, side walls, and a cap for selected faces. Adjacent selected faces are currently rejected because region-aware extrusion is not implemented.
- Inset: creates an inner face and surrounding boundary faces for selected faces. Adjacent selected faces are currently rejected because region-aware inset is not implemented.
- Bevel: attempts a chamfer of selected manifold edges on supported quad topology; unsupported or topologically unsafe results are rejected without changing the mesh.
- Loop Cut: splits one selected quad face and inserts the split vertices into adjacent face boundaries. This is not a continuous edge-loop traversal or multi-face cut tool.

Operations validate finite geometry, non-degenerate faces, edge incidence, and preservation of the input boundary-edge count for manifold inputs. If a post-edit invariant fails, the complete pre-operation mesh is restored.

## Advanced operation capability boundary

Boolean union/difference/intersection, subdivision surfaces, and remeshing are roadmap capabilities, not implemented operations in this module. No public API or geometry backend for them currently exists. The GPlatform.MeshOperations.AdvancedScope compile-time test verifies that these capabilities are not exposed prematurely. It is a capability-boundary regression test, not an algorithm correctness test.

Algorithm-specific Boolean, subdivision, and remeshing tests must be delivered with real implementations, declared topology support, deterministic failure semantics, and geometric fixtures. Do not add placeholder methods or tests that only assert a stub returns false.

## Ownership

The sole authoritative module path is Levels/Level_4_3D_Content_Creation_and_Editing/MeshOperations/.
The shared mesh data model remains owned by MeshEditing/GeometryCore. This module consumes that model through GPlatform::PrimitiveFactory and does not duplicate mesh storage or topology infrastructure.

## Build and tests

The module exports GPlatform::MeshOperations and registers GPlatform.MeshOperations and GPlatform.MeshOperations.AdvancedScope when GPLATFORM_BUILD_TESTS=ON. Test compiler flags are selected per compiler instead of unconditionally passing MSVC switches to every toolchain.

The geometry suite covers closed-manifold preservation for individual and sequential operations, finite output, invalid selections/parameters, and exact rollback of vertices, edges, faces, indices, normals, selection, and selection mode.

No build, test, runtime integration, or visual validation is claimed unless actually executed. No GitHub Actions workflow is started by this change.
