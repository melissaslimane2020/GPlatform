# GPlatform Mesh Editing — System 39
## Official Technical Audit, Capability Specification, Gap Analysis, and Professional Engineering Roadmap

**Repository:** `melissaslimane2020/GPlatform`  
**Canonical module:** `Levels/Level_4_3D_Content_Creation_and_Editing/MeshEditing/`  
**Target branch:** `main`  
**Document status:** Architecture and implementation roadmap; not a claim that planned features already exist.  
**Audit basis:** Repository files inspected on 2026-12-16. This is a source/documentation review; no build, test, runtime, performance, or visual validation is claimed.

---

## 1. Executive assessment

MeshEditing is the geometry-editing foundation for GPlatform's 3D content creation workflow. Its responsibility is to provide a reliable, renderer-independent editable polygon mesh model and the editing capabilities that operate on that model. It must become the authoritative place where editable mesh topology, component selection, geometry transformations, and mesh-editing workflows are defined.

The repository already documents a meaningful foundation:

- Polygon mesh data with vertices, faces, derived edges, triangulated indices, and normals.
- Topology validation and rebuilding.
- Vertex, edge, and face selection.
- Basic component transformations.
- Procedural primitive creation.
- Initial polygon operations and a basic interactive D3D11 modeling viewport.
- Integration points with dedicated Geometry Undo/Redo, Mesh Operations, and Mesh Serialization systems.

However, the current documented state is explicitly an initial modeling viewport, not a complete professional modeling environment. Sculpting, UV workflows, modifier stacks, robust retopology, comprehensive mesh diagnostics, production-grade selection/picking, and a dedicated complete Modeling Studio workspace are either documented as absent or remain insufficiently specified. The current test and build setup also deserves a focused correctness and portability review.

**Strategic recommendation:** evolve MeshEditing as a layered, non-destructive, testable geometry-editing platform. Do not build a monolithic editor class or place every geometry-related responsibility into this module. Preserve the ownership boundaries of neighboring systems and connect them through stable public contracts.

## 2. Mission, scope, and quality bar

### 2.1 Mission

Provide professional polygon-mesh authoring and editing for game-ready and high-quality 3D assets, from primitive/blockout work through detailed modeling, cleanup, optimization, validation, and handoff to the asset pipeline.

### 2.2 Primary users and workflows

1. Technical artists creating props, environments, modular assets, and characters.
2. 3D artists performing component-level polygon modeling.
3. Level designers creating and modifying geometry without leaving GPlatform.
4. Character and animation workflows that need clean, stable, deformable meshes.
5. Technical teams validating geometry before asset registration, rendering, collision generation, or export.

### 2.3 Non-goals and ownership boundaries

MeshEditing must not become the owner of unrelated systems:

- **Geometry Undo/Redo — System 42:** owns shared geometry snapshot/history behavior. MeshEditing should consume its public API, not create a competing history engine.
- **Mesh Serialization — System 41:** owns the versioned native mesh persistence format. MeshEditing should use its serialization contract rather than invent a second file format.
- **Mesh Operations — System 40:** owns the shared operation implementation where the repository has assigned it that responsibility. MeshEditing's UI/session invokes these public operations; it must not duplicate their authoritative algorithms.
- **Primitive Factory — System 38 / GeometryCore:** currently provides primitive creation and the renderer-independent mesh foundation in the nested GeometryCore component. Preserve the existing canonical implementation and resolve naming/ownership clarity deliberately rather than creating a second mesh model.
- **Asset Registry / asset storage:** owns persistent asset identity, registration, and project asset location. MeshEditing requests registration through its API.
- **Scene/world systems:** own scene object identity, hierarchy, transforms, and world state. Editing a mesh asset must not silently mutate unrelated scene objects.
- **Rendering systems:** own GPU resources, shaders, draw submission, and render lifecycle. The editable mesh model must remain renderer-independent.
- **Import/export systems:** own format adapters where already established. MeshEditing supplies validated geometry through stable contracts.

### 2.4 Professional quality bar

A feature is complete only when it has:
- A documented public contract and clear ownership.
- Validated input, bounded resource use, and deterministic failure behavior.
- Correct behavior on supported topology and explicit rejection of unsupported cases.
- Undo/redo integration where the action changes editable state.
- Unit, regression, and integration tests appropriate to its risk.
- Viewport/editor integration when it is an interactive feature.
- Save/load persistence where the feature's data must survive a session.
- Performance measurements for large-mesh operations.
- User-facing feedback for success, rejection, and recoverable errors.
- No fake implementation, placeholder success, or UI-only controls.

## 3. Current repository state — verified from inspected files

### 3.1 Existing mesh data model

The inspected public header is:

`GeometryCore/include/GPlatform/Modeling/Geometry/Mesh.hpp`

It currently declares:

- `Vec3` with addition, subtraction, and scalar multiplication.
- `MeshVertex` containing position and normal.
- `MeshEdge` containing two vertex indices.
- `MeshFace` containing a vertex-index loop and normal.
- `SelectionMode` with Vertex, Edge, and Face.
- `Mesh` with name, vertices, edges, faces, triangulated indices, component selection arrays, and current selection mode.
- Validation, topology rebuilding, normal recalculation, selection, select-all, and selected-component transform methods.
- `PrimitiveFactory` methods for Cube, Plane, Circle, UVSphere, Cylinder, Cone, Torus, and Capsule.

This is a useful minimal polygon representation, but it is not yet a complete production mesh data model.

### 3.2 Existing documented editor functionality

The inspected `MODELING_STUDIO.md` documents:

- Initial interactive viewport with primitive creation.
- Vertex/edge/face selection and Shift-additive selection.
- Move, Rotate, and Scale tools with axis handles.
- View orbit and zoom.
- Extrude, Inset, Bevel, and Loop Cut toolbar actions.
- Ctrl+Z / Ctrl+Y integration for viewport transform drags.
- Save/Load through the dedicated versioned `.gpmesh` serialization system.
- Project asset-directory constraints and Asset Registry registration for saved native meshes.
- Face picking using projected triangles and depth.
- Marquee selection for vertices, edges, and faces.

These are documented capabilities, not independently runtime-verified in this audit.

### 3.3 Explicitly documented limitations

The existing modeling document identifies:

- The viewport is an initial modeling viewport, not a complete modeling UI.
- Face picking and marquee selection still need clipping-aware and difficult concave-polygon test coverage.
- Axis drag scaling is an approximation and needs perspective-accurate handling.
- Sculpt brushes are not implemented.
- UVs and UV editing are not implemented.
- Modifier stacks are not implemented.
- A dedicated complete Modeling Studio workspace is not implemented.
- Bevel is limited to selected manifold edges whose incident faces are quads; unsupported topology is rejected.
- Extrude and inset process selected faces independently; adjacent multi-face regions still need shared-boundary cleanup.
- Direct Asset Browser selection/opening for native `.gpmesh` assets remains a follow-up item.

These limitations should remain visible in release planning until resolved and tested.

### 3.4 Build and test observations requiring attention

The inspected GeometryCore CMake file creates the static target `GPlatformPrimitiveFactory`, exposes `GPlatform::PrimitiveFactory`, and registers `PrimitiveFactorySystemTests` when `GPLATFORM_BUILD_TESTS` is enabled.

The inspected test source includes only `GPlatform/Modeling/Geometry/Mesh.hpp` but also uses `UndoRedoStack`. The visible Mesh.hpp declaration does not declare that type. This is an **apparent include/dependency defect** that must be checked against the actual build configuration and corrected by including the owning System 42 public header and linking its target, or by moving the history test into System 42's own test suite. Do not solve it by copying the history implementation into GeometryCore.

The inspected test CMake block also passes MSVC-specific options unconditionally to the test target. Make compiler options conditional by compiler so that the module remains portable across supported toolchains.

The target name `GPlatformPrimitiveFactory` is understandable for the nested primitive component, but the containing system is MeshEditing. Document this distinction clearly and avoid silently renaming exported targets if downstream consumers already depend on them. Any target rename must include a deliberate compatibility/migration plan.

No conclusion about successful compilation or test execution is made here.

## 4. Capability matrix and missing capabilities

Status vocabulary:
- **Documented existing:** described in inspected source/documentation; not independently runtime-verified.
- **Partial / constrained:** some functionality exists, but known restrictions prevent professional completion.
- **Missing / not documented:** no implementation was established by the inspected material. Verify repository-wide ownership before creating a new implementation.
- **Proposed:** target capability for the roadmap.

| Capability | Current evidence/status | Professional target |
|---|---|---|
| Polygon mesh data | Documented existing | Stable, versioned, validated mesh data contract |
| Vertex/edge/face components | Documented existing | Robust adjacency-aware component model |
| Topology rebuilding | Documented existing | Incremental updates and deterministic rebuild |
| Mesh validation | Documented existing | Manifold, winding, degeneracy, self-intersection and attribute diagnostics |
| Primitive creation | Documented existing | Extensible parameterized primitive library |
| Basic transforms | Documented existing | Precise pivot, coordinate-space, snapping and transform constraints |
| Selection and picking | Partial / constrained | GPU-assisted or robust CPU picking, clipping, occlusion, lasso and loop/ring selection |
| Extrude / inset | Partial / constrained | Region-aware operations with shared-boundary handling |
| Bevel | Partial / constrained | Robust multi-edge/vertex bevel with corner patches and explicit failure modes |
| Loop cut | Initial toolbar operation documented | Topology-safe multi-loop cuts, edge slides and preview |
| Undo/redo | Delegated to System 42 | Atomic operation transactions and clear cross-system contract |
| Save/load | Delegated to System 41 | Round-trip tests, schema migration, corruption handling |
| Sculpting | Explicitly not implemented | Production brush engine and optional dynamic topology |
| UV editing | Explicitly not implemented | UV channels, seams, unwrap, pack, inspect and edit |
| Modifier stack | Explicitly not implemented | Non-destructive, ordered, evaluable modifier graph |
| Retopology | Not established | Manual and assisted retopology, symmetry, snapping and topology checks |
| Subdivision surfaces | Not established | Catmull–Clark evaluation and crease support |
| Normals / hard-surface shading | Basic normals documented | Split/custom normals, smoothing groups and normal diagnostics |
| Mesh attributes | Not established | UVs, tangents, colors, material slots, skin weights, generic attributes |
| Mesh islands / regions | Not established | Connected components, boundary loops and region selection |
| Boolean modeling | Not established in this module | Robust boolean integration through the owning operation/geometry service |
| Symmetry / mirroring | Not established | Live symmetry plane, clipping, merge and mirrored editing |
| Snapping | Not established | Vertex/edge/face/grid/increment snapping |
| Proportional editing | Not established | Falloff-based neighborhood transforms |
| Geometry nodes/procedural stack | Not established | Parameterized, reproducible procedural operations where justified |
| LOD / decimation | Not established | Quality-controlled simplification through the correct optimization owner |
| Collision mesh preparation | Not established | Explicit collision geometry workflow and validation |
| Import interoperability | Not established here | Contract-based adapters for approved formats |
| Export interoperability | Native format documented | Validated handoff to export systems and round-trip checks |
| Large mesh performance | No benchmark evidence inspected | Benchmarks, memory budgets, incremental evaluation and background jobs |
| Dedicated workspace | Explicitly not implemented | Professional workspace with tool panels, properties, status and asset integration |
| Accessibility / localization | Not established | Keyboard navigation, discoverable shortcuts, localization and accessible feedback |

## 5. Recommended target architecture

### 5.1 Layered architecture

Keep the geometry engine separate from the editor UI and renderer.

```text
MeshEditing/
  README.md
  CMakeLists.txt
  docs/
    MESH_EDITING_ARCHITECTURE.md
    MESH_EDITING_ROADMAP.md
    MESH_EDITING_API_CONTRACTS.md
    MESH_EDITING_VALIDATION.md
    MESH_EDITING_PERFORMANCE.md
  GeometryCore/                 # Existing canonical mesh/primitive foundation
  MeshEditingCore/              # Proposed: editor-independent edit session and contracts
  MeshSelection/                # Proposed: component/region selection and picking contracts
  MeshToolRuntime/              # Proposed: tool lifecycle, parameters, previews, transactions
  MeshDiagnostics/              # Proposed: geometry diagnostics and repair reports
  Sculpting/                    # Proposed: sculpt engine, brushes, spatial acceleration
  UVEditing/                    # Proposed: UV data/editing integration
  ModifierEvaluation/           # Proposed: non-destructive modifier evaluation
  Retopology/                   # Proposed: retopology workflows
  ModelingWorkspace/            # Proposed: UI/workspace integration
  tests/
    unit/
    integration/
    regression/
    fixtures/
  benchmarks/
  samples/
```

This is a **target layout**, not a claim that these directories currently exist. Create each submodule only when it has a real implementation, public contract, build target, tests, and clear ownership. If an existing repository module already owns one of these responsibilities, integrate with it instead of creating a duplicate.

### 5.2 Dependency flow

Recommended logical flow:

```text
Modeling Workspace / Viewport
          |
          v
Tool Runtime + Edit Session
          |
          +------> Selection / Picking
          |
          +------> Mesh Operations (System 40 public API)
          |
          +------> Geometry Core (System 38 public API)
          |
          +------> Geometry Undo/Redo (System 42 public API)
          |
          +------> Mesh Serialization (System 41 public API)
          |
          v
Validated Editable Mesh Result
          |
          +------> Asset Registry / project asset APIs
          |
          +------> Scene integration APIs
          |
          +------> Rendering client / viewport upload
```

The diagram is conceptual. Actual target names and public interfaces must be read from the owning modules before implementation.

### 5.3 Core design principles

1. **Single source of truth:** one authoritative mesh model; no editor-only shadow copy that diverges from saved/runtime geometry.
2. **Renderer independence:** geometry algorithms must not require D3D11, OpenGL, Vulkan, or GPU objects.
3. **Stable identity:** do not rely exclusively on raw array indices as persistent component identity across topology-changing operations. Introduce stable element IDs or explicit remapping where required.
4. **Explicit topology:** define vertex-edge-face adjacency and boundary/non-manifold semantics.
5. **Transactional editing:** each user operation has validated input, preview, commit/cancel, and a single undoable result.
6. **Non-destructive where appropriate:** modifiers and procedural operations should preserve source data and allow reevaluation.
7. **Deterministic behavior:** same input and parameters should produce reproducible results within documented numeric tolerances.
8. **Safe failure:** invalid operations must not leave partially mutated meshes.
9. **Resource budgets:** cap untrusted/imported geometry sizes and bound temporary memory.
10. **Versioned contracts:** public data and serialization changes require compatibility and migration notes.

## 6. Detailed engineering requirements

### 6.1 Production mesh data model

Extend the mesh model deliberately to support:

- Vertex positions and stable IDs.
- Polygon faces with well-defined winding.
- Edges and explicit adjacency: vertex-to-edge, vertex-to-face, edge-to-face, face neighbors.
- Boundary loops and connected components.
- Per-corner attributes where seams or split normals require discontinuous values.
- Multiple UV channels.
- Tangents and bitangents with handedness.
- Vertex colors and generic named attributes.
- Material-slot assignment per polygon.
- Skinning weights and skeleton references through the character/animation ownership contract.
- Crease and smoothing data where subdivision/shading needs it.
- Bounds, topology revision, attribute revision, and cached derived-data revisions.

Do not put every attribute into a monolithic struct if a typed attribute layer is more maintainable. Define ownership, serialization, copy semantics, and invalidation rules for all cached data.

### 6.2 Topology and geometry invariants

Define and test:
- Valid index ranges and non-empty/allowed face sizes.
- No repeated consecutive vertex indices in a face.
- No zero-length edges within tolerance.
- Consistent winding rules.
- Degenerate and near-zero-area face detection.
- Boundary and non-manifold edge classification.
- Duplicate vertex/edge/face detection.
- Connected component discovery.
- Consistent adjacency after every topology edit.
- Triangulation validity and stable polygon-to-triangle mapping.
- Finite numeric values; reject NaN and infinity.
- Explicit coordinate-space and unit conventions.

A validator should return structured diagnostics (severity, code, element IDs, explanation, suggested repair), not only a boolean and free-form string.

### 6.3 Selection and picking

Required modes:
- Vertex, edge, face, object, island, connected region, boundary loop, and edge ring.
- Single, additive, subtractive, toggle, invert, grow, shrink, linked, and select-through behavior where applicable.
- Box, circle, lasso, and paint selection.
- Front/visible-only and through-selection modes.
- Occlusion-aware selection.
- Stable selection after topology edits through element remapping.
- Selection filters and symmetry-aware selection.

Picking must correctly account for camera projection, clipping planes, depth, viewport scaling, high-DPI coordinates, backface policy, and concave polygons. GPU ID picking may be used as an acceleration path, but CPU validation and a deterministic fallback should remain available.

### 6.4 Transform and interaction system

Implement:
- Local, world, view, normal, and custom coordinate spaces.
- Median, active element, cursor, individual origins, and custom pivots.
- Move, rotate, scale, shear where justified, and numeric entry.
- Axis and plane constraints.
- Grid and increment snapping.
- Vertex, edge, face, surface, and cursor snapping.
- Proportional editing with configurable falloff.
- Soft selection and symmetry-aware transforms.
- Correct perspective and orthographic drag math.
- Cancel/commit semantics and atomic undo transactions.
- Keyboard shortcuts and discoverable tooltips.

A drag preview must not corrupt the committed mesh. Cancellation restores the exact pre-operation state.

### 6.5 Modeling operations

Build a coherent operation catalog, not unrelated one-off toolbar handlers:

**Core operations**
- Extrude region, individual faces, and along normals.
- Inset region and individual faces.
- Bevel edges and vertices with segments, profile, width modes, clamp overlap, and corner handling.
- Loop cut and edge slide.
- Knife / plane cut / bisect.
- Bridge edge loops.
- Fill boundary loops and holes.
- Delete vertices, edges, faces, dissolve, merge, split, separate, duplicate.
- Connect vertices and subdivide edges/faces.
- Flip/recalculate normals.
- Weld by distance.
- Transform and align components.
- Symmetrize and mirror.

**Advanced operations**
- Boolean union, difference, and intersection through the correct geometry/operation owner.
- Solidify and shell generation.
- Weighted normals and hard-surface cleanup.
- Subdivision surfaces.
- Remesh and voxel remesh.
- Decimation and topology-preserving simplification.
- Curve/profile-driven extrusion and sweep.
- Parametric construction and procedural stacks.

Each operation needs:
- Typed parameter schema and defaults.
- Preconditions and supported topology.
- Preview result.
- Commit/cancel.
- Deterministic error codes.
- Undo/redo integration.
- Attribute propagation rules.
- Topology remapping.
- Unit, regression, and performance tests.

### 6.6 Sculpting

A professional sculpting subsystem should include:
- Brush framework with radius, strength, falloff, spacing, symmetry, and pressure input where supported.
- Move/Grab, Draw, Clay, Clay Strips, Smooth, Flatten, Fill, Scrape, Inflate, Pinch, Crease, Mask, and Trim families.
- Screen-space and world-space radius modes.
- Stroke sampling and stable interpolation.
- Stroke preview, commit, cancel, and undo.
- Masking and face sets.
- Spatial acceleration (BVH or equivalent) for brush queries.
- Multiresolution and/or dynamic topology as separate, explicitly selected workflows.
- Remeshing with topology and attribute preservation rules.
- Performance budgets and adaptive quality for large meshes.

Do not describe a spatial displacement brush as dynamic topology. These are different capabilities.

### 6.7 UV editing and mesh attributes

Provide:
- UV channel creation and management.
- Seam marking and seam validation.
- Island selection, packing, rotation, scaling, and alignment.
- Unwrap algorithms behind a replaceable interface.
- Distortion and overlap visualization.
- Texel-density measurement and normalization.
- UV transfer and projection.
- Tangent-space consistency.
- Per-corner data support to preserve UV and normal seams.

UV editing may be implemented in a dedicated owning module if one is introduced; MeshEditing should integrate it through a stable public contract.

### 6.8 Non-destructive modifier architecture

Design a modifier stack with:
- Ordered modifier instances and typed parameters.
- Enabled/disabled state and viewport/render evaluation policy.
- Source mesh preservation.
- Deterministic evaluation and caching.
- Dependency invalidation.
- Apply, reorder, duplicate, remove, and reset.
- Per-modifier diagnostics.
- Serialization/versioning through the correct persistence contract.

Initial modifier candidates: Mirror, Subdivision Surface, Bevel, Solidify, Array, Weld, Weighted Normal, Decimate, Triangulate, Remesh. Prioritize based on actual GPlatform workflows and avoid implementing an empty UI shell.

### 6.9 Retopology and production readiness

Target capabilities:
- Manual quad drawing and extrusion.
- Surface snapping and shrinkwrap-like projection through an explicit geometry contract.
- Symmetry.
- Edge-flow guidance and loop/ring tools.
- Density and spacing controls.
- Boundary preservation.
- Quad-dominant output where feasible.
- Projection error and topology-quality reports.
- Separate high-poly source and low-poly target.
- Bake handoff for normal/AO maps through the owning baking system.

Retopology must be treated as a major subsystem, not a single automatic button.

### 6.10 Modeling workspace and UX

The target workspace should provide:
- Central 3D viewport.
- Tool shelf with contextual tools.
- Component selection mode controls.
- Tool settings and numeric properties.
- Scene/object or mesh hierarchy where applicable.
- Mesh statistics and diagnostics.
- Operation history integration with System 42.
- Asset Browser integration for native mesh assets.
- Save/load status and unsaved-change indicators.
- Context-sensitive help and keyboard shortcuts.
- Clear error reporting and progress for long operations.
- Workspace layout persistence.

The workspace must operate on the selected editable mesh and must not accidentally modify unrelated scene objects or the entire project.

## 7. Performance, memory, and scalability

Establish benchmark baselines before optimizing. At minimum benchmark:
- Mesh validation.
- Adjacency rebuild.
- Normal recalculation.
- Triangulation.
- Selection/picking.
- Extrude, inset, bevel, and loop cut.
- Modifier evaluation and cache invalidation.
- Sculpt stroke latency.
- Save/load and asset registration.

Measure several mesh sizes and topology patterns, including non-manifold and pathological inputs. Record CPU time, peak temporary memory, allocations, and responsiveness.

Recommended engineering measures:
- Incremental topology updates where safe.
- Revision-based cache invalidation.
- Spatial acceleration structures for picking/sculpting.
- Background execution for expensive non-interactive jobs.
- Cancellation and progress reporting.
- Bounded work queues and memory budgets.
- Avoid copying the entire mesh for every mouse-move preview.
- Preserve a simple deterministic path for small meshes and tests.

Do not publish arbitrary performance promises until benchmarks are collected on supported hardware.

## 8. Testing and verification strategy

### 8.1 Unit tests

Cover:
- Mesh invariants and validation diagnostics.
- Topology and adjacency construction.
- Primitive generation boundaries and parameter validation.
- Selection semantics and remapping.
- Transform math in every coordinate space.
- Every operation's preconditions, output invariants, and failure atomicity.
- Attribute propagation and invalidation.
- Serialization integration through System 41.
- Undo/redo integration through System 42.

### 8.2 Regression and property tests

Include:
- Randomized valid meshes within bounded sizes.
- Invalid indices, NaN/infinity, degenerate faces, duplicate vertices, non-manifold edges.
- Repeated operation sequences.
- Undo-all / redo-all equivalence.
- Save-load-save round trips.
- Topology invariants after every operation.
- Deterministic output checks.
- Fuzzing of imported mesh data with strict resource limits.

### 8.3 Integration tests

Verify:
- Modeling session to viewport data flow.
- Viewport selection to authoritative mesh selection.
- Tool preview to commit/cancel.
- Operation to System 42 history.
- Save/load through System 41.
- Asset Registry registration and Asset Browser opening.
- Scene/runtime consumer receives the committed mesh correctly.
- Rendering client refreshes GPU buffers without owning the editable model.

### 8.4 Manual acceptance scenarios

1. Create a primitive, edit vertices/edges/faces, save, close, reopen, and compare.
2. Perform an operation, undo, redo, and verify exact geometry restoration.
3. Cancel an in-progress tool and verify no committed data changed.
4. Edit adjacent faces with extrude/inset and inspect shared boundaries.
5. Apply bevel to supported and unsupported topologies and verify clear behavior.
6. Select through clipped, concave, overlapping, and occluded geometry.
7. Open a registered `.gpmesh` from the Asset Browser.
8. Test large meshes while monitoring interaction latency and memory.
9. Confirm the editor does not mutate unrelated scene objects.

### 8.5 Honest verification reporting

Every implementation report must separate:
- Source changes made.
- Build commands actually run and their results.
- Tests actually run and their results.
- Runtime/visual checks actually performed.
- Platforms not tested.
- Known remaining defects.

A source review is not a build. A passing unit test is not proof of full editor integration. A registered button is not proof of a functioning modeling tool.

## 9. Phased implementation roadmap

### Phase 0 — Baseline and contract hardening
- Map all current source files, CMake targets, consumers, and tests.
- Resolve the apparent UndoRedoStack test include/link dependency.
- Make compiler options conditional and verify supported toolchains.
- Document canonical ownership of GeometryCore versus MeshEditing.
- Define mesh invariants, error codes, and public API compatibility policy.
- Add missing test fixtures and a baseline benchmark harness.

**Exit criteria:** dependency graph is documented; existing tests compile/run on the declared toolchains; no duplicate mesh model is introduced.

### Phase 1 — Production mesh core
- Add stable element identity/remapping.
- Add adjacency and boundary-loop structures.
- Add structured validation reports.
- Add attribute channels and revision-based cache invalidation.
- Harden triangulation and normal generation.
- Add robust topology regression/property tests.

**Exit criteria:** all supported mesh mutations preserve documented invariants and fail atomically.

### Phase 2 — Professional selection and transform
- Implement robust picking and clipping-aware selection.
- Add island/region/loop/ring selection.
- Add coordinate spaces, pivots, snapping, numeric input, and proportional editing.
- Correct perspective/orthographic gizmo math.
- Add interaction cancellation and transaction tests.

**Exit criteria:** predictable selection and transforms across camera modes, high-DPI viewport sizes, and difficult geometry.

### Phase 3 — Modeling operations
- Complete region-aware extrude and inset.
- Expand bevel with robust corner handling.
- Complete loop cut/slide, knife, bridge, fill, dissolve, merge, split, and normals tools.
- Add operation previews, typed parameters, error reporting, and history integration.
- Establish operation conformance tests.

**Exit criteria:** every exposed operation has a tested implementation, clear topology support, preview/commit/cancel, and undo/redo behavior.

### Phase 4 — Modeling workspace
- Build a dedicated workspace around the existing viewport and tool runtime.
- Integrate tool settings, properties, statistics, diagnostics, shortcuts, and Asset Browser.
- Add save-state feedback and project-safe asset workflows.
- Ensure editing scope is restricted to the selected mesh.

**Exit criteria:** an artist can complete a common prop-modeling workflow without relying on hidden developer-only paths.

### Phase 5 — Non-destructive modeling
- Introduce modifier graph/evaluation architecture.
- Deliver Mirror, Bevel, Subdivision, Solidify, Array, Weld, and Triangulate in a tested order.
- Add caching, source preservation, and serialization compatibility.

**Exit criteria:** modifiers can be reordered, edited, disabled, reevaluated, and applied without losing the source unexpectedly.

### Phase 6 — Sculpting and remeshing
- Build brush/stroke runtime and spatial acceleration.
- Add core sculpt brushes, masking, symmetry, and stroke history.
- Add remesh/multiresolution strategy with explicit topology behavior.

**Exit criteria:** sustained interactive sculpting on benchmark meshes with stable undo and no silent geometry corruption.

### Phase 7 — UV and retopology workflows
- Add UV channels, seams, unwrap/pack, distortion and texel-density tools.
- Add manual retopology and assisted projection.
- Integrate high-to-low bake handoff with the owning baking system.

**Exit criteria:** a documented path from source mesh to clean game-ready mesh and usable UVs.

### Phase 8 — Optimization, interoperability, and release quality
- Add mesh simplification/LOD integration.
- Add collision preparation and diagnostics.
- Complete import/export handoffs through their owning modules.
- Run performance, fuzz, regression, and compatibility suites.
- Publish supported asset limits and feature status.

**Exit criteria:** reproducible, validated production asset workflows with measured performance and clear failure diagnostics.

## 10. Suggested future files and their responsibilities

These are proposed additions, not existing files. Names should be reconciled with the repository's actual naming conventions before creation.

| Proposed file | Responsibility |
|---|---|
| `docs/MESH_EDITING_ARCHITECTURE.md` | Component boundaries, dependency graph, data flow |
| `docs/MESH_EDITING_API_CONTRACTS.md` | Public API, ownership, versioning, error semantics |
| `docs/MESH_EDITING_VALIDATION.md` | Topology invariants and diagnostic catalog |
| `docs/MESH_EDITING_PERFORMANCE.md` | Benchmark methodology and measured results |
| `MeshEditingCore/include/.../MeshEditSession.hpp` | Edit-session lifecycle and transaction boundaries |
| `MeshEditingCore/include/.../MeshElementId.hpp` | Stable element identity and remapping contracts |
| `MeshSelection/include/.../MeshSelectionQuery.hpp` | Selection queries and selection modes |
| `MeshToolRuntime/include/.../MeshTool.hpp` | Tool lifecycle, parameters, preview, commit, cancel |
| `MeshDiagnostics/include/.../MeshDiagnostic.hpp` | Structured geometry diagnostics |
| `Sculpting/include/.../SculptBrush.hpp` | Brush configuration and stroke contract |
| `UVEditing/include/.../UVEditSession.hpp` | UV editing session and channel contract |
| `ModifierEvaluation/include/.../MeshModifier.hpp` | Non-destructive modifier contract |
| `tests/unit/` | Focused unit tests by subsystem |
| `tests/integration/` | Cross-system contract tests |
| `tests/regression/fixtures/` | Known difficult and malformed meshes |
| `benchmarks/` | Reproducible performance workloads |

Do not create empty files to make the directory look complete. Add a file when its API and behavior are ready to be implemented and tested.

## 11. Architectural decisions that must be recorded

Before large-scale implementation, record decisions for:

1. Polygon representation and adjacency ownership.
2. Stable element IDs and remapping policy.
3. Per-vertex versus per-corner attribute storage.
4. Triangulation strategy and polygon-to-triangle mapping.
5. Numeric precision and geometric tolerance policy.
6. Thread-safety and background operation rules.
7. Transaction and undo boundaries across System 40/41/42.
8. Modifier source/evaluated mesh ownership.
9. Serialization compatibility and migration policy.
10. Supported mesh sizes and memory limits.
11. D3D11 viewport integration boundary and future renderer portability.
12. Error taxonomy and diagnostic severity.
13. Public target naming and compatibility policy.

## 12. Release acceptance checklist

A production release of MeshEditing should not be declared until:

- [ ] One canonical editable mesh model exists.
- [ ] Public contracts and module ownership are documented.
- [ ] Topology invariants are enforced and tested.
- [ ] Stable component identity/remapping is available where needed.
- [ ] Selection and picking handle clipping, occlusion, and difficult polygons.
- [ ] Transform tools support correct coordinate spaces, pivots, constraints, and snapping.
- [ ] Every exposed modeling operation has a real implementation and topology tests.
- [ ] Every committed edit integrates with the designated undo/redo owner.
- [ ] Save/load uses the designated serialization owner and passes round-trip tests.
- [ ] The workspace edits only the intended mesh.
- [ ] Asset Browser and registry integration are verified.
- [ ] Sculpting, UV, modifiers, and retopology are either delivered or clearly excluded from the declared release scope.
- [ ] Performance and memory behavior are benchmarked.
- [ ] Regression and malformed-input tests pass.
- [ ] Platform/toolchain support is stated accurately.
- [ ] Documentation distinguishes implemented, partial, planned, and unverified functionality.

## 13. External engineering references

Use these as technical reference points, not as permission to copy code or assume feature parity:

- [Blender Manual — Mesh Editing](https://docs.blender.org/manual/en/latest/modeling/meshes/editing/index.html): broad modeling workflow and operation taxonomy.
- [Blender Manual — Sculpting](https://docs.blender.org/manual/en/latest/sculpt_paint/sculpting/index.html): brush, masking, and sculpt workflow concepts.
- [Blender Manual — UV Editing](https://docs.blender.org/manual/en/latest/modeling/meshes/uv/index.html): UV editing workflow concepts.
- [CGAL Polygon Mesh Processing](https://doc.cgal.org/latest/Polygon_mesh_processing/index.html): robust polygon-mesh processing concepts and algorithms.
- [libigl](https://libigl.github.io/): geometry processing algorithms and data-oriented design references.
- [OpenMesh](https://www.graphics.rwth-aachen.de/software/openmesh/): half-edge mesh data structure and topology concepts.
- [glTF 2.0 specification](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html): interoperability considerations for mesh attributes and asset exchange.

Evaluate licenses, platform compatibility, build size, performance, and maintenance before adopting any external dependency.

## 14. Final recommendation

The highest-value route is not to add dozens of buttons at once. First harden the mesh model, topology invariants, element identity, operation transactions, and cross-system contracts. Then make selection and core modeling operations reliable. After that, build the workspace and add non-destructive modifiers, sculpting, UV editing, and retopology as separately testable capabilities.

This order reduces rework: advanced tools depend on stable topology, attributes, transactions, and selection. Building them before those foundations are reliable would create fragile features and duplicate logic.

**Definition of success:** MeshEditing becomes a dependable, renderer-independent modeling platform that produces validated, editable, serializable, optimized assets and integrates cleanly with GPlatform's asset, scene, rendering, undo/redo, and higher-level content workflows. It should aim for professional capability and reliability through measured delivery—not unsupported claims of being “better than every other tool.”
