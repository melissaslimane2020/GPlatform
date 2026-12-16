# Mesh Operations — System 40
## Official System Specification, Gap Analysis, and Professional Engineering Roadmap

**Canonical module:** `Levels/Level_4_3D_Content_Creation_and_Editing/MeshOperations/`  
**Repository:** `melissaslimane2020/GPlatform`  
**Target branch:** `main`  
**System identity:** Level 4 · 3D Content Creation and Editing · System 40  
**Document status:** Architecture and implementation specification  
**Assessment basis:** Source and build-file inspection of the current `main` tree. This document is not a claim that builds, tests, runtime integration, or visual acceptance have been executed.

---

## 1. Executive definition

Mesh Operations is the geometry-editing operation layer responsible for applying deterministic, validated changes to an editable polygon mesh. It is not the complete mesh editor, viewport, sculpting system, mesh data model, asset pipeline, or undo/redo owner. It supplies the actual geometry operations that higher-level editing tools invoke.

Its long-term purpose is to provide a dependable, extensible, production-grade operation engine for hard-surface modeling, organic asset preparation, game-ready geometry, and general polygon modeling.

The system must ultimately support:

- Vertex, edge, face, boundary, region, loop, and connected-component aware operations.
- Robust topology-aware algorithms for regular, irregular, concave, non-planar, boundary, and supported non-manifold inputs.
- Typed parameters, validation, preview, commit, cancel, diagnostics, and deterministic results.
- Atomic edits with reliable undo/redo integration.
- Correct propagation and remapping of mesh attributes and element identity.
- Scalable execution, cancellation, progress reporting, and measurable performance.
- Integration with the canonical mesh model, editing session, selection, viewport, serialization, asset, and rendering systems without duplicating their ownership.
- A stable public API and explicit compatibility guarantees.

**Quality objective:** professional capability and reliability comparable to established DCC modeling workflows, achieved through verifiable implementation and benchmarks. No feature should be advertised as production-ready merely because a declaration, menu item, or button exists.

## 2. Current repository inventory

The following inventory reflects the inspected module tree on `main` at the time of this audit.

| Current path | Observed responsibility |
|---|---|
| `CMakeLists.txt` | Builds the static `GPlatformMeshOperations` target and exposes alias `GPlatform::MeshOperations`. |
| `include/GPlatform/Modeling/Geometry/MeshOperations.hpp` | Public static API for four operations. |
| `src/MeshOperations.cpp` | Current implementations of Extrude, Inset, Loop Cut, and Bevel. |
| `tests/MeshOperationsTests.cpp` | Small executable test covering basic primitive cases and one invalid parameter. |
| `README.md` | Brief module ownership, operation summary, build/test registration, and level dependency rules. |

### 2.1 Current public API

The current header exposes:

- `ExtrudeFaces(Mesh&, float distance)`
- `InsetFaces(Mesh&, float amount)`
- `BevelSelectedEdges(Mesh&, float amount)`
- `LoopCut(Mesh&, float factor = 0.5f)`

All operations return `bool`, mutate the supplied mesh directly, and use selection stored on the mesh.

### 2.2 Current behavior documented or visible in source

- **Extrude:** creates offset face vertices, side faces, and a cap for selected faces.
- **Inset:** creates an inner face and surrounding faces for selected faces.
- **Bevel:** attempts a constrained chamfer of selected manifold edges; source comments explicitly restrict it to manifold quad neighborhoods while corner-intersection handling is unavailable.
- **Loop Cut:** currently splits selected quad faces at an interpolation factor; it is not yet a complete continuous edge-loop cutting and sliding workflow.
- The implementations rebuild topology and validate the resulting mesh. Some paths retain a full pre-operation mesh copy and restore it when validation fails.
- The module consumes the shared mesh type through the existing PrimitiveFactory dependency. The shared mesh model remains owned by GeometryCore; MeshOperations must not create a competing mesh representation.

### 2.3 Current tests

The current test executable uses a cube primitive and checks a small number of expected outcomes:

- A basic single-face extrude.
- A basic single-face inset.
- A basic selected-quad loop cut.
- A bevel success/failure safety condition.
- Rejection of an invalid zero-distance extrude.

This is a useful smoke-test foundation, not comprehensive topology or production conformance coverage.

## 3. Findings: what is missing or limited

The items below are based on the inspected public API, implementation, tests, and CMake file. They distinguish concrete current limitations from capabilities that are simply not present in this module yet.

### 3.1 Operation algorithm limitations

1. **Extrude is not yet a complete region-aware extrude.** Selected faces are processed face by face. Shared boundaries between adjacent selected faces require region-aware handling so internal walls are not generated and shared vertices are not duplicated incorrectly. Missing variants include individual-face extrusion, region extrusion, along-normal extrusion, constrained extrusion, and interactive extrusion/offset.
2. **Inset is not a general polygon offset solver.** The current implementation moves face vertices toward a face center using a scalar interpolation. That is not equivalent to a true geometric inset for arbitrary polygons. Concave boundaries, narrow features, corner intersections, offset collisions, per-face mode, region mode, and robust clamping require dedicated algorithms.
3. **Bevel is narrowly constrained.** The source explicitly restricts the implementation to selected manifold edges adjacent to quad faces. A production bevel needs robust corner patches, multiple segments, profile control, width modes, overlap clamping, vertex bevels, angle limits, boundary policies, and deterministic rejection of unsupported cases.
4. **Loop Cut is a face split, not a complete loop tool.** A professional loop cut must discover an edge ring through connected topology, handle poles and interruptions, support multiple cuts, preview the resulting path, and provide edge slide with stable constraints. Unsupported topology must be diagnosed rather than silently approximated.
5. There is no complete catalog for knife, bisect, bridge, fill, merge, dissolve, split, duplicate, connect, subdivide, weld, delete, normals, mirror, symmetrize, solidify, Boolean, remesh, or simplification operations.
6. There is no declared operation capability matrix describing supported polygon sizes, boundary behavior, manifold requirements, degeneracy rules, and attribute behavior.

### 3.2 API and transaction limitations

- A boolean return value cannot explain invalid parameters, unsupported topology, self-intersections, numerical failure, resource exhaustion, or cancellation. A structured result and stable error taxonomy are required.
- Operations have no typed parameter objects, per-operation defaults, parameter range metadata, or versioned schemas.
- The public API does not expose a uniform preview/commit/cancel lifecycle.
- Direct mutation of `Mesh&` makes transaction boundaries, selection restoration, and undo integration harder to reason about. The operation engine should use an explicit edit transaction contract while preserving the canonical mesh owner.
- Full mesh copies for every operation can become expensive for large assets. Introduce a measured strategy for transactional snapshots, reversible deltas, or copy-on-write; do not optimize before correctness and benchmark baselines exist.
- No stable element identity or topology remapping contract is exposed by this API. Vertex/edge/face indices can change after topology edits; downstream selection, UVs, attributes, and history must be updated safely.

### 3.3 Mesh data and attribute limitations

The operation layer must define and test propagation rules for:

- Vertex positions and vertex attributes.
- Per-face material assignment and face attributes.
- Per-corner UVs, split normals, tangents, and other discontinuous attributes.
- Creases, sharp edges, seams, smoothing groups, and custom attributes.
- Selection sets and active element.
- Stable element IDs and old-to-new element mappings.

Do not assume that rebuilding topology and normals alone preserves all artist-authored data. Per-corner data is especially important for UV seams and hard-normal boundaries.

### 3.4 Validation and numerical robustness

A production operation engine needs explicit policies for:

- Finite values, tolerances, coordinate scale, and precision.
- Zero-length edges, duplicate vertices, degenerate faces, and zero-area polygons.
- Non-planar and concave polygons.
- Boundary and non-manifold edges.
- Duplicate or inconsistent winding.
- Self-intersection and invalid generated topology.
- Inverted faces and normal orientation.
- Extremely large coordinates and near-coincident geometry.
- Maximum element counts, memory budgets, and denial-of-service resistant input limits.

Validation should return structured diagnostics with element references and severity. It must not collapse every failure into `false`.

### 3.5 Testing gaps

The current test file is small and cube-centric. Missing coverage includes:

- Triangles, n-gons, concave polygons, non-planar faces, open surfaces, boundaries, poles, disconnected islands, and non-manifold input.
- Multiple adjacent selected faces and overlapping selections.
- Invalid indices, NaN/infinity, extreme scales, degenerate edges, and repeated vertices.
- Exact topology counts and geometric invariants for each operation.
- Attribute and UV preservation.
- Selection and element remapping.
- Failure atomicity: mesh, selection, attributes, and revision must remain unchanged on failure/cancel.
- Undo/redo round trips and save/load round trips through their owning systems.
- Property-based and randomized tests, fuzzing with bounded resource use, and regression fixtures.
- Performance benchmarks for different mesh sizes and topology patterns.
- Cross-platform compiler coverage.

### 3.6 Build and packaging gaps

The module's test target currently passes MSVC-style compile options unconditionally, whereas the production library guards its MSVC options. The test options should be compiler-specific, with equivalent warning and assertions configuration for supported toolchains. The module should also verify that test registration dependencies are initialized by the parent build and that install/export usage is tested from a consumer project.

The current CMake target is a sound initial standalone target, but the package contract should additionally document public include paths, transitive dependencies, exported target behavior, supported compilers, and installation-consumer verification.

## 4. Ownership and dependency boundaries

Mesh Operations is an operation provider. It must not become the owner of every neighboring mesh-editing concern.

### 4.1 Ownership rules

| Concern | Canonical owner / contract |
|---|---|
| Shared mesh representation, primitive mesh construction, core topology storage | Existing GeometryCore / PrimitiveFactory owner |
| Geometry-changing algorithms | MeshOperations (System 40) |
| Edit-session lifetime and transaction coordination | Mesh editing/session owner |
| Selection state and selection queries | Selection subsystem / editing-session contract |
| Undo and redo history | System 42 (use its published API; do not duplicate a second history stack) |
| Mesh serialization and version migration | System 41 (use its published persistence contract) |
| Viewport drawing, picking, gizmos, and GPU buffers | Viewport/rendering owners |
| Asset registration, browser, import/export | Asset and interchange owners |
| Sculpting, UV editing, modifiers, retopology | Dedicated owning subsystems when present; integrate through documented contracts |

The module may define operation-specific data structures, results, diagnostics, and topology mappings, but it must not fork the shared mesh model or duplicate the authoritative undo, serialization, asset, or rendering systems.

### 4.2 Dependency rules

- Level 4 may depend on Level 4 modules through documented, acyclic public contracts and on lower levels.
- No Level 4 component may introduce a dependency from a lower level back into Level 4.
- Same-level dependencies must be explicit, minimal, and acyclic.
- The public dependency should remain renderer-independent. GPU or viewport implementation details do not belong in the core geometry algorithm target.
- Keep one authoritative implementation under this module path. Do not create parallel MeshOperations implementations elsewhere.

## 5. Target architecture

The recommended architecture separates operation description, validation, execution, topology mutation, and transaction integration. It should remain modular without splitting every small helper into a separate library prematurely.

### 5.1 Logical pipeline

```text
User / Tool / Script Request
          |
          v
Typed Operation Parameters + Selection Snapshot
          |
          v
Preflight Validation + Capability Check
          |
          v
Operation Plan / Topology Preview
          |
          v
Transactional Geometry Executor
          |
          +----> Topology Mutation
          +----> Element ID / Selection Remapping
          +----> Attribute Propagation
          +----> Normal / Tangent Invalidation
          |
          v
Post-operation Validation
          |
          +---- failure/cancel ---> Rollback (exact original state)
          |
          v
Commit Result + Change Set + Diagnostics
          |
          +----> System 42 Undo/Redo
          +----> System 41 Persistence (when saved)
          +----> Viewport / GPU Cache Invalidation
          +----> Asset / Scene consumers
```

### 5.2 Core contracts

Define stable interfaces for the following concepts (names are proposals and must be reconciled with existing repository naming conventions):

- **OperationDescriptor:** stable operation ID, display name, category, version, parameter schema, and declared capabilities.
- **OperationParameters:** typed, validated inputs; no unstructured stringly-typed parameter bags.
- **OperationContext:** immutable selection snapshot, coordinate conventions, tolerance policy, cancellation token, and execution limits.
- **OperationPreflight:** supported/unsupported status, warnings, affected element estimate, and actionable diagnostics.
- **OperationPlan:** deterministic description of expected topology changes and preview data.
- **OperationResult:** success/failure/cancelled status, stable error code, diagnostics, affected element IDs, remapping, and change-set reference.
- **MeshEditTransaction:** begin, preview, commit, rollback; one committed operation corresponds to one coherent undo unit unless an explicit compound operation is requested.
- **TopologyRemap:** old-to-new and new-to-source mappings for vertices, edges, faces, and corners.
- **AttributeTransferPolicy:** explicit interpolation, copy, recompute, or invalidation policy for every attribute domain.
- **OperationRegistry:** optional registration and discovery mechanism for tools and scripts, with deterministic IDs and versioned descriptors. Do not make the registry a runtime dependency of low-level geometry algorithms.

### 5.3 Error model

Use a stable error taxonomy, for example:

- `InvalidParameter`
- `EmptySelection`
- `InvalidSelection`
- `UnsupportedTopology`
- `NonManifoldInput`
- `DegenerateGeometry`
- `SelfIntersection`
- `NumericalFailure`
- `ValidationFailed`
- `ResourceLimitExceeded`
- `Cancelled`
- `InternalInvariantViolation`

Diagnostics should identify the affected element(s), explain the reason, and where possible suggest a safe correction. Error codes are API contracts and should not be casually renamed.

## 6. Required operation catalog

Prioritize correctness and shared infrastructure over the number of tools. Every exposed operation must have a real algorithm, a declared support matrix, deterministic behavior, tests, and transaction semantics.

### 6.1 Core polygon modeling

1. **Extrude**
   - Region, individual faces, and selected boundary loops.
   - Along face normals, averaged region normal, axis, or custom direction.
   - Numeric offset, constraints, and optional individual mode.
   - Correct shared-boundary treatment for adjacent selected faces.
2. **Inset**
   - Region inset and individual-face inset.
   - True edge-offset geometry with corner joins.
   - Thickness/depth options, boundary policies, and overlap clamping.
3. **Bevel**
   - Edge and vertex bevel.
   - Segment count, profile, width modes, clamp overlap, angle limits, and corner patches.
   - Explicit boundary and non-manifold policies.
4. **Loop Cut and Edge Slide**
   - Edge-ring discovery, multiple cuts, interpolation, preview, and edge sliding.
   - Pole, triangle, n-gon, boundary, and interruption behavior must be defined.
5. **Knife / Bisect / Plane Cut**
   - Screen/world-space input contracts, robust intersection, cut-through policy, and cap/fill behavior.
6. **Bridge Edge Loops**
   - Boundary correspondence, twist correction, segment count, and incompatible-loop diagnostics.
7. **Fill / Grid Fill / Hole Repair**
   - Boundary-loop validation, winding, planar and non-planar policies, and quality checks.
8. **Subdivide / Connect**
   - Edge and face subdivision, interpolation, and attribute propagation.
9. **Merge / Weld / Dissolve / Split / Separate / Delete / Duplicate**
   - Explicit merge distance, target policy, seam handling, connected-region semantics, and selection remapping.
10. **Normals and cleanup**
    - Recalculate, flip, smooth, sharp-edge handling, degenerate cleanup, and duplicate removal.

### 6.2 Advanced geometry operations

- Mirror and symmetrize with axis, clipping, merge threshold, and source-side policy.
- Solidify / shell generation with thickness, offset, rim, and boundary handling.
- Boolean union, difference, and intersection using a robust geometry backend or a dedicated owner; do not claim robustness until validated against difficult solids.
- Subdivision surfaces with documented boundary and crease behavior.
- Remesh (voxel and surface approaches) with explicit topology and attribute trade-offs.
- Decimation and topology-preserving simplification with error bounds.
- Curve/profile-driven extrusion and sweep.
- Weighted normals and hard-surface cleanup.
- Parametric/procedural operation chains.

These advanced operations should be delivered in stages. A feature should not be added to the public catalog until its support and failure behavior are testable.

## 7. Non-destructive and interactive operation model

The operation engine should support both direct edits and a non-destructive evaluation path where appropriate.

### 7.1 Interactive lifecycle

Every interactive modeling tool should follow:

1. Activate tool and capture immutable starting state.
2. Validate selection and parameters.
3. Generate preview without corrupting committed geometry.
4. Update preview from input changes without unbounded full-mesh copying.
5. Commit exactly once as a coherent transaction.
6. Cancel and restore the exact original mesh, selection, and attributes.
7. Publish diagnostics and cache invalidation only after a successful commit.

### 7.2 Modifier/evaluation integration

A separate modifier owner may use Mesh Operations algorithms as reusable evaluators. The modifier architecture should provide:

- Ordered modifier instances with typed, versioned parameters.
- Enabled/disabled and viewport/render evaluation policies.
- Source mesh preservation and evaluated mesh ownership.
- Deterministic evaluation, cache keys, and revision-based invalidation.
- Apply, reorder, duplicate, remove, and reset.
- Serialization through System 41.
- Undo integration through System 42.

Initial modifier candidates: Mirror, Bevel, Subdivision, Solidify, Array, Weld, Weighted Normal, Decimate, and Triangulate. Do not place a modifier stack UI in this module unless the module is explicitly assigned that ownership.

## 8. Performance, scalability, and reliability

Performance targets must be established by benchmarks on declared hardware rather than invented in advance.

Required engineering capabilities:

- Revision counters and selective cache invalidation.
- Efficient adjacency and boundary-loop traversal.
- Spatial acceleration where algorithms need picking or neighborhood queries.
- Incremental topology updates when they are proven correct.
- Bounded temporary memory and configurable element limits.
- Cancellation and progress reporting for expensive operations.
- Background execution only when thread-safety and commit synchronization are explicit.
- Deterministic results for identical inputs and parameters.
- No concurrent mutation of the same mesh without an explicit synchronization contract.
- Allocation and memory telemetry in benchmark builds.

Benchmark at multiple mesh sizes and topology patterns:

- Preflight validation and full validation.
- Adjacency and boundary-loop construction.
- Normal/tangent recomputation.
- Extrude, inset, bevel, and loop cut.
- Boolean, remesh, subdivision, and simplification when implemented.
- Preview update latency and commit/rollback cost.
- Peak temporary memory and allocation counts.

Record compiler, build type, CPU, memory, mesh characteristics, median and tail latency, and result validity. Do not publish performance claims without reproducible measurements.

## 9. Test and verification strategy

### 9.1 Unit tests

Each operation needs tests for:

- Valid input and expected geometric result.
- Parameter boundaries and invalid values.
- Empty and invalid selection.
- Supported and unsupported topology.
- Boundary, manifold, and non-manifold cases.
- Degenerate and extreme geometry.
- Attribute propagation and element remapping.
- Deterministic output.
- Failure/cancel atomicity.
- Selection preservation or documented selection replacement.

### 9.2 Property and fuzz tests

- Generate bounded random meshes with known invariants.
- Apply random operation sequences and validate after every committed edit.
- Fuzz malformed imported mesh structures under strict memory/time limits.
- Verify no invalid index, NaN, infinity, or unbounded allocation escapes validation.
- Verify deterministic replay for a fixed seed.
- Preserve every discovered defect as a named regression fixture.

### 9.3 Integration tests

Verify actual contracts with:

- GeometryCore / PrimitiveFactory.
- Editing session and selection owner.
- System 42 undo/redo.
- System 41 serialization and version migration.
- Viewport preview, commit, cancel, and GPU cache invalidation.
- Asset registry and asset browser where relevant.
- Scene/runtime consumers receiving the committed mesh.
- Script/tool callers using the same public API as the UI.

### 9.4 Manual acceptance scenarios

1. Extrude two adjacent selected faces and verify no unwanted internal wall or seam is created.
2. Inset a concave polygon and a narrow region; verify valid geometry or a clear safe rejection.
3. Bevel a manifold cube edge, a corner with multiple selected edges, a boundary edge, and an unsupported non-manifold edge.
4. Loop-cut a continuous ring across multiple connected quads, including a pole/interruption case.
5. Preview an operation, cancel it, and compare the entire mesh and selection with the original state.
6. Commit an operation, undo, redo, and verify exact expected geometry and attributes.
7. Save and reload an edited mesh through System 41 and compare the result.
8. Run operations on disconnected islands and multiple selected regions.
9. Exercise large meshes while monitoring responsiveness and peak memory.
10. Confirm only the intended editable mesh changes and unrelated scene objects remain untouched.

### 9.5 Honest verification reports

Every implementation report must separately state:

- Files and source code changed.
- Build commands actually executed and their results.
- Tests actually executed and their results.
- Runtime and visual scenarios actually checked.
- Platforms/toolchains not checked.
- Remaining defects and unsupported topology.

A source inspection is not a build. A successful compile is not proof of runtime integration. A unit test is not proof of visual quality. A menu item or API declaration is not proof of a functional operation.

## 10. Recommended module file layout

This is a target organization, not a statement that these files already exist. Add files only with real responsibilities and implemented behavior; do not create empty placeholders.

```text
MeshOperations/
├── CMakeLists.txt
├── README.md
├── MESH_OPERATIONS_SYSTEM_SPECIFICATION.md
├── include/
│   └── GPlatform/Modeling/Operations/
│       ├── MeshOperation.hpp
│       ├── MeshOperationResult.hpp
│       ├── MeshOperationError.hpp
│       ├── MeshOperationContext.hpp
│       ├── MeshOperationParameters.hpp
│       ├── MeshOperationDescriptor.hpp
│       ├── MeshOperationTransaction.hpp
│       ├── MeshTopologyRemap.hpp
│       ├── MeshAttributeTransfer.hpp
│       ├── ExtrudeOperation.hpp
│       ├── InsetOperation.hpp
│       ├── BevelOperation.hpp
│       ├── LoopCutOperation.hpp
│       ├── KnifeOperation.hpp
│       ├── BridgeOperation.hpp
│       ├── SubdivideOperation.hpp
│       ├── BooleanOperation.hpp
│       └── MeshOperationRegistry.hpp
├── src/
│   ├── Core/
│   │   ├── MeshOperationTransaction.cpp
│   │   ├── MeshOperationValidation.cpp
│   │   ├── MeshTopologyRemap.cpp
│   │   └── MeshAttributeTransfer.cpp
│   ├── Extrude/
│   ├── Inset/
│   ├── Bevel/
│   ├── LoopCut/
│   ├── Knife/
│   ├── Bridge/
│   ├── Subdivide/
│   ├── Boolean/
│   └── MeshOperationRegistry.cpp
├── tests/
│   ├── unit/
│   ├── integration/
│   ├── property/
│   ├── regression/
│   │   └── fixtures/
│   └── support/
└── benchmarks/
    ├── CMakeLists.txt
    └── MeshOperationsBenchmarks.cpp
```

The current public include path may need a compatibility transition rather than an abrupt rename. Preserve existing consumers through a forwarding header or documented deprecation window if the public path changes. The exact split into source subdirectories should follow actual implementation size and build needs.

## 11. Recommended implementation roadmap

### Phase 0 — Baseline and contract hardening

- Inventory all callers and current mesh invariants.
- Confirm canonical ownership of Mesh and topology data.
- Document selection semantics, coordinate conventions, tolerances, and attribute domains.
- Fix compiler-specific CMake test options.
- Define structured errors, operation result, and test fixtures.
- Establish baseline performance benchmarks.

**Exit gate:** the existing module builds on declared toolchains, tests run, ownership is clear, and API failure semantics are documented.

### Phase 1 — Reliable operation foundation

- Introduce preflight validation and structured diagnostics.
- Introduce transaction and exact rollback semantics.
- Define element identity/remapping and attribute transfer contracts.
- Add broad topology and failure-atomicity tests.
- Avoid breaking the existing public API until migration is planned.

**Exit gate:** supported operations either produce valid, documented results or reject safely without changing the original mesh.

### Phase 2 — Correct core operations

- Rework region-aware Extrude.
- Implement geometric Inset with robust corner and overlap handling.
- Complete Bevel with corner patches and segments.
- Implement continuous Loop Cut and Edge Slide.
- Add Knife and Bisect.
- Provide preview/commit/cancel and System 42 integration.

**Exit gate:** every core operation passes its support matrix, topology, attribute, transaction, and regression tests.

### Phase 3 — Modeling operation completeness

- Bridge loops, Fill, Grid Fill, Subdivide, Connect.
- Merge, Weld, Dissolve, Split, Separate, Duplicate, Delete.
- Normal and cleanup operations.
- Mirror and Symmetrize.
- Add operation registry only where it improves real tool/script discovery.

**Exit gate:** the common polygon modeling workflow is available through a consistent, documented operation contract.

### Phase 4 — Advanced geometry

- Solidify, Boolean, subdivision surfaces, remesh, decimation, weighted normals, and procedural operations.
- Evaluate external algorithm dependencies only after license, platform, maintenance, and performance review.
- Add hard test fixtures for difficult geometry and failure cases.

**Exit gate:** advanced operations meet declared robustness and performance acceptance criteria.

### Phase 5 — Non-destructive evaluation and production integration

- Integrate with the modifier/evaluation owner.
- Add cache invalidation, deterministic reevaluation, and source preservation.
- Complete System 41 persistence and System 42 undo/redo workflows.
- Complete viewport and asset pipeline integration.

**Exit gate:** artists can edit, preview, commit, undo, save, reload, and reuse assets without losing data.

### Phase 6 — Optimization and release quality

- Optimize only from benchmark evidence.
- Run regression, property, fuzz, integration, and performance suites.
- Publish supported mesh limits and topology matrix.
- Complete API documentation, examples, migration notes, and platform support statements.

**Exit gate:** reproducible production workflows, documented limitations, and measured performance on supported platforms.

## 12. Documentation and developer experience deliverables

As the system matures, maintain:

- `README.md`: concise purpose, build target, public entry points, and quick example.
- This specification: full scope, audit, ownership, architecture, gaps, and roadmap.
- API reference: operation signatures, parameter ranges, errors, and compatibility.
- Topology support matrix: operation versus polygon/topology conditions.
- Validation guide: invariants, tolerance policy, and diagnostic catalog.
- Integration guide: editing session, selection, System 41, System 42, viewport, and assets.
- Performance guide: reproducible benchmarks and measured results.
- Migration notes: public API and serialized data compatibility changes.
- Examples: small real programs using the public target and valid mesh inputs.

Documentation must track delivered code. Mark planned capabilities as planned, partial behavior as partial, and unverified behavior as unverified.

## 13. Release acceptance checklist

A production-ready release must satisfy all applicable items:

- [ ] One canonical mesh model and topology owner; no duplicate representation.
- [ ] Public operation contracts, typed parameters, and stable error codes.
- [ ] Documented topology support matrix and numerical tolerance policy.
- [ ] Correct region-aware Extrude and true geometric Inset.
- [ ] Robust Bevel with defined corner, segment, and overlap behavior.
- [ ] Continuous Loop Cut and Edge Slide.
- [ ] Preview, commit, cancel, and exact rollback.
- [ ] Stable element remapping and attribute/UV preservation.
- [ ] System 42 undo/redo integration.
- [ ] System 41 save/load and migration integration.
- [ ] Viewport and GPU cache invalidation integration.
- [ ] Unit, property, regression, fuzz, and integration tests.
- [ ] Cross-platform CMake configuration and install-consumer test.
- [ ] Reproducible performance and memory benchmarks.
- [ ] Documented limitations, supported platforms, and mesh-size limits.
- [ ] No placeholder implementation advertised as complete.
- [ ] No build, test, runtime, or visual validation claim without execution evidence.

## 14. Architectural decisions to record before major expansion

Create concise decision records for:

1. Shared mesh representation and topology ownership.
2. Element identity and remapping.
3. Vertex, edge, face, and per-corner attribute storage.
4. Polygon triangulation and polygon-to-triangle mapping.
5. Floating-point precision and geometric tolerance policy.
6. Boundary and non-manifold operation policies.
7. Transaction, rollback, and undo boundaries.
8. Attribute interpolation and invalidation rules.
9. Thread-safety, cancellation, and background execution.
10. Modifier source/evaluated mesh ownership.
11. Persistence and schema/version compatibility.
12. Error taxonomy and diagnostic severity.
13. Public API versioning and deprecation.
14. Supported element counts and memory budgets.
15. Renderer/viewport integration boundary.

## 15. Engineering references

Use these references for algorithmic and workflow study, not as proof of parity or permission to copy implementation:

- [Blender Manual — Mesh Editing](https://docs.blender.org/manual/en/latest/modeling/meshes/editing/index.html)
- [Blender Manual — Sculpting](https://docs.blender.org/manual/en/latest/sculpt_paint/sculpting/index.html)
- [CGAL Polygon Mesh Processing](https://doc.cgal.org/latest/Polygon_mesh_processing/index.html)
- [libigl](https://libigl.github.io/)
- [OpenMesh](https://www.graphics.rwth-aachen.de/software/openmesh/)
- [glTF 2.0 Specification](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html)

Evaluate license compatibility, build size, platform support, maintenance, and performance before introducing a third-party dependency.

## 16. Final engineering recommendation

The highest-value strategy is to make the existing four operations correct, topology-aware, transactional, testable, and integrated before adding a large catalog of new tools. The operation result, topology remapping, attribute propagation, validation, and undo contracts are foundational: bevel, booleans, modifiers, and interactive previews all depend on them.

Do not turn MeshOperations into a monolithic editor. Keep it as a reliable geometry-operation engine, and connect it to the editing workspace, selection, persistence, history, assets, and renderer through explicit contracts.

**Definition of success:** MeshOperations becomes the trusted geometry mutation layer for GPlatform: predictable on supported inputs, explicit about unsupported topology, safe on failure, reversible through the official history owner, respectful of mesh attributes, scalable under measured limits, and reusable by UI tools, scripts, procedural workflows, and higher-level content systems.
