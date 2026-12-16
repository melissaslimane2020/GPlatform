# TransformSystem — Professional Architecture, Audit & Implementation Roadmap

> **Document status:** Architecture specification and repository audit  
> **Repository:** https://github.com/melissaslimane2020/GPlatform  
> **Canonical module:** `Levels/Level_3_3D_World_and_Scenes/TransformSystem/`  
> **Target branch:** `main`  
> **Audit baseline:** Repository contents inspected on 2026-12-16  
> **Important:** This document distinguishes verified current implementation from proposed work. A requirement listed as planned is not implemented merely because it appears here.

---

## 1. Executive purpose

TransformSystem is the authoritative spatial transformation subsystem for GPlatform. It must provide mathematically correct, deterministic, efficient and validated local-to-world transformations for scene entities and all higher-level consumers.

It is not a rendering system, physics engine, scene-identity owner, animation system, or editor UI. It supplies the canonical spatial transform state and evaluation contract used by those systems.

The target is a production-grade subsystem suitable for large 3D scenes, nested hierarchies, animated characters, cameras, physics objects, editor manipulation, imported assets and runtime worlds on supported GPlatform platforms.

## 2. Verified repository snapshot

The inspected module currently contains:

| Path | Verified responsibility |
|---|---|
| `README.md` | Ownership boundary, current conventions and level dependency rules |
| `include/GPlatform/Transform/TransformComponent.hpp` | Local TRS data and WorldTransform matrix container |
| `include/GPlatform/Transform/TransformSystem.hpp` | Public Ensure, SetLocal, GetLocal and GetWorld API |
| `src/TransformSystem.cpp` | Matrix composition, parent-chain traversal and ECS component access |
| `tests/TransformSystemTests.cpp` | Basic hierarchy, local data, world translation/scale defaults and invalid entity tests |

### 2.1 Existing behavior confirmed in source

- Local translation, Euler rotation (radians), and per-axis scale are stored in TransformComponent.
- The implementation builds a 4x4 local matrix from TRS values.
- The documented matrix convention is row-major storage with column-vector point convention.
- World evaluation walks from the requested entity to its ancestors, then multiplies local matrices from root to child.
- Entity identity and parent relationships remain owned by Scene::World.
- TransformSystem is declared as the sole owner of local/world transform operations.
- Ensure, SetLocal, GetLocal and GetWorld are implemented.
- A basic test executable covers a root and child, local readback, simple world translation, missing entity and default transform initialization.

### 2.2 Important observations and limitations

1. Rotation is represented as Euler angles, not a normalized quaternion.
2. GetWorld constructs an ancestor chain and recomputes the matrix on each call; no persistent world-matrix cache is visible in the inspected implementation.
3. No dirty flags or revision counters are visible in the inspected component/API.
4. The public API does not currently expose explicit world setters, world/local conversion helpers, batch evaluation, interpolation or constraints.
5. SetLocal copies caller data without visible finite-value, quaternion, scale or range validation.
6. The inspected tests do not establish correctness for rotations, deep hierarchies, non-uniform scale, negative scale, reparenting, cycle rejection, singular transforms, numerical drift or performance.
7. The inspected module listing contains no module-local benchmark, serialization contract, detailed math contract, compatibility guide or dedicated test suites for these edge cases.
8. The inspected source listing does not establish whether all consumers use this API, whether build registration is complete, or whether duplicate implementations exist elsewhere. Those require a repository-wide integration audit.

These are observations about the inspected files, not claims that no related code exists anywhere else in the repository.

## 3. Non-negotiable ownership and dependency rules

- This module is the sole authoritative implementation of TransformComponent and transform evaluation.
- Do not create a second TransformComponent, WorldTransform, transform cache or competing evaluator in another module.
- Scene::World owns entity identity and parent/child relationships. TransformSystem consumes those relationships through documented public APIs.
- Rendering, camera, physics, animation, import, editor and gameplay systems consume TransformSystem contracts; they must not reimplement hierarchy evaluation.
- Keep dependencies one-way according to GPlatform level architecture. Level 3 may depend on Levels 1–2 and documented acyclic Level 3 APIs, never on higher levels.
- Keep platform-independent transform mathematics separate from renderer-, graphics-API- and UI-specific code.
- Any contract change must document compatibility, migration, and all affected consumers.
- Never claim a feature is integrated unless a real caller uses it and the end-to-end path is verified.

## 4. Target functional scope

### 4.1 Core transform representation

Target canonical local representation:

- Translation: Vector3.
- Rotation: normalized Quaternion as the authoritative orientation representation.
- Scale: Vector3.
- Optional explicit matrix/import representation only where required to preserve source transforms that cannot be represented as TRS.
- Clearly specified units, handedness, up axis, forward axis, matrix layout, vector convention and multiplication order.

Euler angles may remain available as an editor/input convenience, but must be converted at API boundaries and must not be the authoritative runtime orientation.

Required operations:
- Identity construction and reset.
- Translation set/add in local and world spaces.
- Rotation set, compose, rotate-around and look-orientation operations with explicit coordinate-space semantics.
- Scale set and multiplicative operations.
- Matrix compose and decomposition with explicit failure reporting.
- Quaternion normalization, safe interpolation (slerp/nlerp), inverse and composition.
- Point, direction and normal transformation helpers with correct homogeneous semantics.
- Inverse matrix calculation with singularity detection.
- Normal matrix calculation for non-uniform scale consumers where required.

### 4.2 Local and world API

Provide documented, consistent operations equivalent to:

- Ensure(entity)
- SetLocal(entity, value)
- GetLocal(entity, out)
- SetWorld(entity, value, policy)
- GetWorldMatrix(entity, out)
- GetWorldPosition(entity, out)
- GetWorldRotation(entity, out)
- GetWorldScale(entity, out, decompositionPolicy)
- LocalToWorldPoint(entity, localPoint, out)
- WorldToLocalPoint(entity, worldPoint, out)
- TransformDirection and inverse direction conversion
- TryGetInverseWorldMatrix(entity, out)
- MarkDirty(entity)
- Evaluate(entity) and EvaluateAll()/EvaluateDirty()
- SetParent/KeepWorld behavior through the scene hierarchy ownership contract, not by duplicating parent storage.

All APIs must define failure conditions, output behavior on failure, thread-safety and whether they trigger evaluation.

### 4.3 Hierarchy semantics

- Root entity world matrix equals its local matrix.
- Child world matrix equals parent world matrix multiplied by child local matrix under the documented convention.
- Parent edits invalidate all affected descendants.
- Child local edits do not invalidate unrelated siblings.
- Reparenting supports explicit KeepLocal and KeepWorld policies.
- Cycles, invalid parents, self-parenting and stale entity IDs must be rejected.
- Destruction must not leave stale transform references or cached descendants.
- Deep hierarchies must not overflow the call stack; use iterative traversal where appropriate.
- Missing transform components must have a single documented policy: reject evaluation or explicitly initialize identity through a controlled operation. Do not silently invent inconsistent behavior.

### 4.4 Numerical correctness and validation

Validate incoming values before mutation:
- Reject NaN and positive/negative infinity.
- Normalize valid quaternions and reject near-zero quaternion magnitude.
- Define policy for zero scale and near-zero scale; inverse operations must report singularity.
- Define support for negative scale and mirrored transforms.
- Detect decomposition ambiguity and shear.
- Use tolerances appropriate to float precision and scene scale.
- Avoid silent clamping of user data unless the API explicitly documents that behavior.
- Provide structured error/result codes instead of ambiguous bool-only outcomes for advanced operations, while preserving compatibility wrappers if needed.

### 4.5 Evaluation, caching and invalidation

Introduce:
- Cached Local Matrix and World Matrix.
- Local revision and evaluated world revision.
- Dirty state for local data, world data and hierarchy changes.
- Descendant invalidation or equivalent revision-based dependency tracking.
- A deterministic evaluation phase before consumers read transforms.
- Efficient root-to-leaf traversal over dirty subtrees.
- No per-query ancestor-vector allocation in hot paths.
- Optional bulk contiguous output for rendering/physics consumers.
- Counters for dirty nodes, evaluated nodes, cache hits and invalidations.

Cache correctness is more important than premature parallelism. First establish deterministic single-threaded evaluation and invalidation tests. Add parallel subtree evaluation only after proving that hierarchy mutation and reads have a safe synchronization contract.

### 4.6 Performance and scale

Design for:
- Large static scenes with very few changes per frame.
- Dynamic objects and animated hierarchies.
- Large crowds and many transform readers.
- Editor operations that repeatedly modify one selected hierarchy.
- Efficient iteration and minimal allocations.
- Cache-friendly storage consistent with the existing ECS architecture.
- Optional SIMD only where portable correctness and benchmark evidence justify it.
- No hard-coded entity-count assumptions.
- Benchmarks for 1k, 10k, 100k and larger practical entity populations, with varied dirty ratios and hierarchy depths.

Do not introduce a second ECS or duplicate entity ownership to optimize this module.

## 5. Recommended module file structure

The following is the target organization, not a claim that these files already exist. Keep the existing public include path and evolve incrementally.

```text
TransformSystem/
├── README.md
├── ARCHITECTURE.md
├── MATHEMATICS_AND_COORDINATE_CONVENTIONS.md
├── API_CONTRACT.md
├── PERFORMANCE.md
├── COMPATIBILITY_AND_MIGRATION.md
├── include/
│   └── GPlatform/Transform/
│       ├── TransformComponent.hpp
│       ├── TransformSystem.hpp
│       ├── TransformTypes.hpp
│       ├── TransformResult.hpp
│       ├── TransformOperations.hpp
│       ├── TransformEvaluation.hpp
│       ├── TransformConstraints.hpp
│       └── TransformDiagnostics.hpp
├── src/
│   ├── TransformSystem.cpp
│   ├── TransformOperations.cpp
│   ├── TransformMath.cpp
│   ├── TransformEvaluation.cpp
│   ├── TransformInvalidation.cpp
│   ├── TransformValidation.cpp
│   ├── TransformConstraints.cpp
│   └── TransformDiagnostics.cpp
├── tests/
│   ├── TransformComponentTests.cpp
│   ├── TransformMathTests.cpp
│   ├── TransformHierarchyTests.cpp
│   ├── TransformCacheTests.cpp
│   ├── TransformValidationTests.cpp
│   ├── TransformReparentingTests.cpp
│   ├── TransformNumericalStabilityTests.cpp
│   ├── TransformIntegrationTests.cpp
│   └── TransformSystemTests.cpp
├── benchmarks/
│   ├── TransformEvaluationBenchmarks.cpp
│   └── README.md
└── docs/
    ├── diagrams/
    ├── examples/
    └── decisions/
        ├── ADR-001-Quaternion-Canonical-Rotation.md
        ├── ADR-002-Transform-Matrix-Convention.md
        ├── ADR-003-Dirty-Propagation-And-Caching.md
        └── ADR-004-Reparenting-And-Shear-Policy.md
```

Add only files that have real responsibilities and are registered in the module build. Avoid splitting code into empty wrappers or placeholder files merely to match this tree.

## 6. Mathematics and convention contract

Before expanding APIs, publish one canonical convention document and enforce it in tests.

It must specify:
- Right-handed or left-handed coordinate system.
- World up, forward and right axes.
- Translation and rotation units.
- Quaternion component order and multiplication semantics.
- Euler conversion order and intrinsic/extrinsic interpretation.
- Row-major or column-major storage.
- Row-vector or column-vector multiplication.
- TRS multiplication order.
- Parent-child composition order.
- Clip-space conventions are outside this module and belong to the relevant graphics API contract.
- Point versus direction transformation.
- Normal transformation using inverse transpose when applicable.
- Matrix inversion and decomposition failure policy.
- Shear, reflection, negative scale and singular transform policy.

The current README states row-major 4x4 storage and column-vector point convention, with local rotation described as Euler radians composed X then Y then Z. Preserve compatibility deliberately; do not casually change these conventions.

## 7. Integration contracts

### Scene::World
- Remains the owner of entity identity and parent relationships.
- Exposes stable, validated hierarchy traversal/change notifications or an equivalent contract.
- TransformSystem reacts to hierarchy changes without owning a duplicate graph.
- Entity destruction and reparenting invalidate affected transform state.

### Rendering
- Consume evaluated world matrices through a stable read API or bulk snapshot.
- Do not compute parent chains inside draw calls.
- Provide correct normal transforms for non-uniform scaling.
- Define when transform evaluation occurs relative to culling, render extraction and frame submission.

### Cameras
- Camera world pose must use the same transform authority.
- View matrix is derived from the inverse camera world transform.
- Handle singular camera transforms with explicit errors.
- Define camera forward/up convention centrally.

### Physics
- Define when physics writes transforms and when simulation reads them.
- Avoid ambiguous ownership between dynamic rigid-body pose and visual transform.
- Use explicit synchronization phases and interpolation snapshots.
- Scale changes affecting collider dimensions must be handled by the physics integration contract, not hidden inside transform math.

### Animation and skeletal systems
- Animation writes local joint transforms through documented APIs.
- Transform evaluation order must be explicit relative to animation sampling and skinning.
- Support parent hierarchy and joint matrices without duplicating world transform logic.
- Skinning-specific inverse bind matrices remain owned by the skeletal/animation domain.

### Asset import/export
- Preserve imported node hierarchy and transforms.
- Define conversion for glTF TRS and matrix-authored nodes.
- Handle coordinate-system conversion and unit conversion at import/export boundaries.
- Round-trip tests must detect unintended transform drift.
- Preserve non-TRS transforms where required or report unsupported shear explicitly.

### Editor and gizmos
- Support local, parent and world manipulation spaces.
- Define pivot and transform orientation behavior.
- Provide undo/redo-friendly value snapshots and change notifications.
- Gizmos must call the public Transform API, never mutate private caches directly.
- Keep editor dependencies out of the runtime module.

## 8. Constraints and advanced operations

After the core is stable, consider optional, independently testable capabilities:
- Look-at orientation with robust up-vector fallback.
- Translation/rotation/scale limits.
- Parent-space and world-space constraints.
- Copy transform and maintain-offset constraints.
- Aim constraints and attachment sockets.
- Transform interpolation for fixed-step simulation/render smoothing.
- Transform blending for animation transitions.
- Pivot-aware operations.
- Transform snapshots and deterministic replay support.
- Explicit transform-space conversion utilities.

Constraints must be opt-in, deterministic, cycle-safe and evaluated in a documented order. Do not let constraints create hidden parent relationships or bypass the hierarchy owner.

## 9. Required tests and acceptance criteria

### Math correctness
- Identity, translation, rotation and scale.
- Combined TRS with known expected points.
- Quaternion normalization and composition.
- Quaternion interpolation edge cases.
- Matrix multiplication and inverse.
- Point, direction and normal transforms.
- Non-uniform and negative scale.
- Singular matrix/inverse failure.
- Decomposition with and without shear.
- Large and very small magnitudes within documented limits.

### Hierarchy correctness
- Root, child, grandchild and deep hierarchy.
- Multiple roots and siblings.
- Parent movement invalidates descendants.
- Child edit leaves siblings unchanged.
- Reparent KeepLocal and KeepWorld.
- Self-parent and cycle rejection.
- Missing/deleted parent and entity lifecycle.
- Deep hierarchy without recursion overflow.
- No stale cached values after hierarchy edits.

### Cache and evaluation
- Repeated reads produce cache hits.
- Unchanged entities are not recomputed.
- Dirty parent invalidates exactly the affected descendants.
- Multiple edits before evaluation coalesce correctly.
- EvaluateAll and EvaluateDirty return identical results.
- Stable deterministic results across repeated runs.
- No stale data under the documented mutation/read threading model.

### Integration
- Scene hierarchy integration.
- Camera world/view transform integration.
- Render extraction uses evaluated transforms.
- Physics synchronization and interpolation.
- Animation hierarchy and skeletal transform integration.
- Import/export round-trip.
- Editor manipulation and undo/redo integration.

### Performance
Record baseline and improved results for:
- Entity count and hierarchy depth.
- Dirty percentage.
- Evaluation time and allocations.
- Cache hit ratio.
- Reparenting/invalidation cost.
- Single-threaded baseline before optional parallel work.

No universal millisecond target should be invented without a defined reference machine, build configuration and workload. Publish reproducible benchmark methodology and measured results.

## 10. Phased implementation roadmap

### Phase 0 — Repository-wide integration audit
- Inspect Level 3 build definitions and test registration.
- Find all TransformComponent, WorldTransform and transform matrix implementations across the repository.
- Find all consumers of Scene::World parent APIs and existing transform APIs.
- Confirm whether the module is linked and tested in actual application targets.
- Record current build/test status without triggering GitHub Actions.

**Exit gate:** dependency map, duplicate-implementation report, consumer list and reproducible local test commands.

### Phase 1 — Mathematical contract and validation
- Document coordinate/matrix/quaternion conventions.
- Add robust finite-value and scale validation.
- Add quaternion math and conversion APIs.
- Add matrix compose, inverse, decomposition and shear policy.
- Preserve existing API through compatibility adapters where feasible.

**Exit gate:** comprehensive math tests and no undocumented convention changes.

### Phase 2 — Hierarchy correctness
- Define hierarchy change notifications or a stable traversal contract with Scene::World.
- Add safe reparent policies.
- Reject cycles and invalid relationships.
- Test entity lifecycle and deep trees.

**Exit gate:** all hierarchy and reparenting tests pass.

### Phase 3 — Cached evaluation
- Add local/world revisions and dirty state.
- Implement deterministic iterative root-to-leaf evaluation.
- Add subtree invalidation and cache reuse.
- Add bulk read/snapshot API where consumers need it.

**Exit gate:** cache tests prove correctness and benchmarks demonstrate reduced repeated work.

### Phase 4 — Consumer integration
- Integrate renderer, cameras, physics, animation, import/export and editor through public contracts.
- Remove duplicate calculations only after each consumer has migrated.
- Add integration tests per consumer.

**Exit gate:** real production callers use the canonical API; no dead API presented as integrated.

### Phase 5 — Advanced features and optimization
- Add optional constraints and interpolation.
- Evaluate SIMD or parallel subtree execution only with benchmark evidence.
- Add diagnostics and profiling counters.
- Stress-test large scenes and lifecycle churn.

**Exit gate:** measured improvement without correctness regressions.

### Phase 6 — Production readiness
- API/ABI compatibility review.
- Documentation and examples.
- Sanitizer and static-analysis coverage where supported.
- Cross-platform build verification for supported targets.
- Performance report and known-limitations register.

**Exit gate:** every claimed capability has implementation evidence, tests, and an identified consumer where integration is required.

## 11. Diagnostics and observability

Provide optional diagnostics without imposing expensive release-build overhead:
- Total transforms.
- Dirty transforms.
- Evaluated transforms per update.
- Cache hits/misses.
- Maximum hierarchy depth.
- Invalid transform input count.
- Failed inverse/decomposition count.
- Cycle/reparent rejection count.
- Evaluation duration and allocation counts in benchmark/debug builds.

Diagnostics must not mutate transform state.

## 12. Compatibility and migration plan

- Keep the canonical module path unchanged.
- Keep the current public include path stable where possible.
- Migrate Euler fields through explicit adapters; do not silently reinterpret existing serialized values.
- Define a serialization version and migration for any persisted transform data.
- If quaternion becomes canonical, define exact component ordering and normalization behavior.
- Update all consumers in dependency order and remove duplicate code only after verified migration.
- Add regression fixtures for old transform data.
- Document any unavoidable API break and its effect on higher levels.

## 13. Security, robustness and failure behavior

Although transforms are not usually a security boundary, malformed data can destabilize the engine:
- Treat imported and serialized transform values as untrusted input.
- Bound hierarchy traversal and detect cycles.
- Avoid unbounded allocations from malformed hierarchies.
- Reject non-finite values before they enter shared world state.
- Never return uninitialized matrices on failure.
- Make failure behavior deterministic and observable.
- Avoid undefined behavior from invalid entity references or concurrent mutation.

## 14. Definition of Done

TransformSystem is not production-ready until all of the following are true:

- [ ] One authoritative transform implementation exists.
- [ ] Coordinate and matrix conventions are documented and tested.
- [ ] Quaternion is the canonical runtime rotation representation.
- [ ] Local and world APIs have explicit semantics and failure contracts.
- [ ] Parent/child composition and reparenting are correct.
- [ ] Cycles and invalid hierarchy states are rejected.
- [ ] Cache invalidation is correct and tested.
- [ ] Evaluation is deterministic and avoids unnecessary recomputation.
- [ ] Invalid numeric inputs are rejected safely.
- [ ] Singular transforms and shear have explicit policies.
- [ ] Rendering and camera consumers use the canonical results.
- [ ] Physics and animation synchronization contracts are verified.
- [ ] Import/export preserves transforms within documented tolerances.
- [ ] Editor changes use public APIs and support undo/redo.
- [ ] Tests cover math, hierarchy, cache, lifecycle and integration.
- [ ] Benchmarks publish reproducible measurements.
- [ ] Build integration is verified locally on supported targets.
- [ ] Documentation accurately labels implemented, partial, planned and unverified capabilities.

## 15. Immediate priorities

The most valuable next work is not to add every advanced feature at once. Execute in this order:

1. Audit build registration and all repository consumers/duplicate implementations.
2. Lock down matrix, coordinate and Euler conventions with regression tests.
3. Add numeric validation and robust quaternion operations.
4. Add hierarchy mutation/reparent contracts and cycle tests.
5. Implement dirty propagation and cached world matrices.
6. Integrate camera/render/physics/animation consumers.
7. Add benchmarks, diagnostics, serialization migration and advanced constraints.

This order protects correctness first, then performance, then broad integration.

## 16. External technical references

These references inform the architectural recommendations; they do not prove that GPlatform already implements the referenced techniques.

- Carnegie Mellon University, *A Transformation Hierarchy*: https://graphics.cs.cmu.edu/courses/15-466-f17/notes/hierarchy.html
- Khronos Vulkan Tutorial, *Optimizing the Scene Graph*: https://github.khronos.org/Vulkan-Site/tutorial/latest/Advanced_glTF/Scene_Graph_Hierarchy/02_engine_expansion.html
- University of Milan, *The Scene Graph*: https://tarini.di.unimi.it/teaching/3DVG2024/04_scene_graph.pdf
- Khronos/glTF transform hierarchy reference: https://salivity.github.io/gltf/article/gl-tf-root-nodes-and-transformation-hierarchies

---

**Final engineering principle:** TransformSystem must be the single, mathematically consistent source of spatial truth for GPlatform. Its success is measured not by the number of classes or files, but by correctness under hierarchy changes, predictable numerical behavior, low update cost, clean integration, and verifiable tests.
