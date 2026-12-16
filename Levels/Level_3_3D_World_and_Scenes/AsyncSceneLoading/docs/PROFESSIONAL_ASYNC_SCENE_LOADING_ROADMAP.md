# Async Scene Loading — Professional Architecture, Audit & Roadmap

> **System:** 29 — Async Scene Loading  
> **Canonical module:** `Levels/Level_3_3D_World_and_Scenes/AsyncSceneLoading/`  
> **Repository:** `melissaslimane2020/GPlatform`  
> **Target branch:** `main`  
> **Document purpose:** authoritative design/audit/implementation plan for taking the asynchronous scene-loading subsystem from its current working foundation to a production-grade engine service.

---

## 1. Executive summary

Async Scene Loading is the engine service responsible for preparing a scene away from the live SceneManager owner thread, validating the candidate, and publishing it only through a controlled owner-thread activation step.

The current implementation already has the most important safety boundary:

**worker threads prepare private scene candidates; only the SceneManager owner thread may activate a completed candidate.**

The next evolution must not weaken this boundary. It must add bounded scheduling, real progress reporting, robust cancellation and shutdown, explicit request policies, resource/dependency orchestration, observability, security limits, and adversarial tests.

This document is a target architecture and gap analysis. Items described as planned are not claims that the feature is already implemented.

## 2. Current repository audit

### 2.1 Files inspected

| File | Current responsibility |
|---|---|
| `README.md` | Module authority, ownership boundary, runtime contract, layout and dependency direction |
| `include/GPlatform/Scene/AsyncSceneLoader.hpp` | Public request API, state/status, worker submission, cancellation, Pump/activation, registry and cleanup |
| `docs/ASYNC_SCENE_LOADING.md` | Thread ownership, integration example and verification notes |
| `tests/AsyncSceneLoadingTests.cpp` | Integration coverage for asynchronous preparation, owner-thread activation, failed input, cancellation and request cleanup |
| `CMakeLists.txt` | Interface target, include paths and conditional dedicated CTest registration |
| `SceneManager/include/GPlatform/Scene/SceneManager.hpp` | Owner-thread activation API and scene lifecycle surface |
| Repository root `CMakeLists.txt` | Includes the AsyncSceneLoading module and its conditional test target |

The audit is based on these source files and their visible contracts. It is not a claim that every consumer, implementation file, serializer internals, or every runtime path in the repository has been exhaustively audited.

### 2.2 Existing capabilities verified in source

- Requests receive monotonically allocated 64-bit identifiers.
- Work is submitted to the existing `Core::JobSystem` at high priority.
- A worker creates a private `Scene` candidate and calls `SceneSerializer::Load`.
- The worker does not intentionally access the active scene, EventBus, editor state, renderer, or GPU resources.
- A successful candidate is marked clean and moves to `ReadyToCommit`.
- `Pump(SceneManager&, maxCommits)` polls ready futures without waiting for unfinished work.
- The first Pump call records the owner thread; later calls from a different thread are rejected.
- Candidate activation is delegated to `SceneManager::ActivateLoadedScene`.
- Cancellation and final commit are serialized with a per-request mutex.
- Status exposes request ID, state, progress estimate, source path and error.
- Terminal requests can be removed with `Forget`; pending work can be counted.
- The destructor requests cancellation through `CancelAll`.
- The dedicated module CMake file defines `GPlatform.AsyncSceneLoading` when `GPLATFORM_BUILD_TESTS` is enabled.
- The repository root includes the module with `add_subdirectory`.

### 2.3 Current state machine

Current states:

```text
Queued -> Loading -> ReadyToCommit -> Committing -> Active
   |         |              |              |
   +---------+--------------+--------------+--> Cancelled (where allowed)

Loading / ReadyToCommit -> Failed
Committing -> Failed or Active
```

The public enum currently contains:
`Queued`, `Loading`, `ReadyToCommit`, `Committing`, `Active`, `Failed`, `Cancelled`.

The implementation rejects cancellation after commit reservation and after terminal completion. Preserve that property.

### 2.4 Important limitations and audit findings

1. **Progress is currently an estimate, not measured work.** The implementation writes fixed milestones (2%, 10%, 90%, 95%, 100%). It must not be presented to users as byte-accurate or stage-accurate progress.
2. **Scheduling policy is minimal.** Requests use high JobSystem priority, but this module does not expose its own bounded admission policy, per-request priority, queue budget, fairness policy, or back-pressure contract.
3. **Request supersession is not a first-class policy.** The docs mention cancelling stale requests when a new scene/project is selected, but the public API shown exposes individual cancellation rather than an explicit latest-request-wins or keyed replacement policy.
4. **Cancellation is cooperative.** A parse already executing may continue until the serializer returns. The loader can discard its result, but the serializer's internal read/parse stages are not shown to accept a cancellation token.
5. **Shutdown is not a full drain protocol.** `CancelAll` sets cancellation flags; it does not itself wait for every worker to finish or report a completed shutdown barrier. The JobSystem lifetime requirement is documented and must remain explicit.
6. **Resource orchestration is not represented in the loader contract.** The current boundary explicitly defers GPU resource creation until after activation. A production pipeline needs a staged hand-off to asset/resource systems without creating GPU objects on worker threads.
7. **No cache contract is exposed.** There is no visible cache key, content hash, invalidation policy, memory budget, or reuse contract in this module's public API.
8. **Diagnostics are request-local and basic.** There are no visible structured stage timings, queue wait times, byte counters, failure categories, trace/correlation hooks, or aggregate telemetry.
9. **Input/resource budgets are not visible in the loader API.** The module needs explicit limits for file size, decompressed size, entity/component counts, nesting, dependency count, and memory budget. Serializer-level enforcement must be audited separately.
10. **Test coverage needs expansion.** Existing tests cover the happy path, old-scene preservation, empty-manager activation, missing-file failure, immediate cancellation and cleanup. They do not visibly establish stress behavior, cancellation during a blocked parse, cancellation/commit race repetition, queue saturation, malformed hostile inputs, memory pressure, shutdown drain, or multi-request ordering.
11. **Documentation and test registration descriptions should be reconciled.** The module has its own dedicated test executable and CTest entry, while the module guide also refers to `GPlatform.WorldLifecycle` as integration coverage. The documentation should identify which tests exercise which contract and avoid implying that one test target contains another target's cases.
12. **Header self-containment should be improved.** The public header uses standard-library facilities such as filesystem paths, exceptions and invalid-argument/logic-error types. It should include every standard header it directly requires rather than relying on transitive includes.
13. **Request retention needs an explicit lifecycle policy.** Terminal requests remain in the registry until `Forget` is called. A long-running editor needs a documented retention cap or caller-owned cleanup policy to prevent unbounded status-record growth.
14. **Request ID exhaustion and duplicate insertion need defined handling.** The 64-bit counter makes exhaustion remote, but a robust public API should define the behavior rather than silently relying on practical impossibility.
15. **The current loader is a scene replacement loader, not a complete world-streaming system.** Spatial chunk streaming, additive scene composition, background asset residency and world partitioning should integrate through documented contracts with their owning modules, not be duplicated here.

## 3. Mission and non-goals

### Mission

Provide a predictable, observable, cancellable and resource-bounded service that prepares a scene candidate asynchronously and activates it atomically through the SceneManager owner thread.

### Non-goals

- Do not replace or duplicate `Core::JobSystem`.
- Do not replace or duplicate `SceneManager` lifecycle ownership.
- Do not create renderer/GPU resources from worker threads.
- Do not implement a second scene serializer inside this module.
- Do not duplicate WorldStreaming, WorldPersistence, AssetReferenceResolution, SceneDependencyGraph, or SceneRuntimeSynchronization.
- Do not turn this module into an editor UI module.
- Do not silently discard unsaved user work.
- Do not claim streaming, caching, prefetching, or resource readiness until each is implemented and verified.

## 4. Target production architecture

### 4.1 Staged pipeline

```text
Client (Editor / Runtime / Project)
          |
          v
Request API + Request Policy
          |
          v
Admission Control / Bounded Queue
          |
          v
JobSystem Worker Scheduling
          |
          v
File Access + Input Budget Checks
          |
          v
Deserialize / Parse / Schema Validation
          |
          v
Semantic Validation + Dependency Plan
          |
          v
Private Candidate Scene Construction
          |
          v
CPU-side Resource Preparation (where supported)
          |
          v
Ready-to-Commit Queue
          |
          v
SceneManager Owner Thread: Revalidate + Commit
          |
          v
Scene Activated Events / Generation Update
          |
          v
Renderer Owner Thread: GPU Resource Upload / Finalization
          |
          v
Telemetry + Request Completion + Cleanup
```

Every stage must publish its state, timings, cancellation behavior, failure category and resource-budget impact. A stage may be skipped only when its contract says it is not required.

### 4.2 Ownership and thread rules

| Operation | Allowed owner |
|---|---|
| File reads and CPU parsing | JobSystem workers |
| Structural/schema/semantic validation | Workers, on private immutable input/candidate |
| Candidate scene construction | Worker, private candidate only |
| Request registry and cancellation coordination | Loader synchronization contract |
| Final SceneManager activation | SceneManager owner thread only |
| EventBus lifecycle publication | Through SceneManager's established activation contract |
| GPU object creation, upload and destruction | Renderer/resource owner thread |
| Editor widgets and UI notifications | Editor/UI owner thread |
| JobSystem shutdown | Engine lifecycle owner, after loader cancellation/drain protocol |

No worker may mutate the active scene, live ECS storage, editor selection, active EventBus subscriptions, renderer state, or GPU resources.

### 4.3 Transactional activation

Activation must remain an all-or-nothing boundary:

1. Candidate is fully parsed and validated.
2. Candidate identity and request policy are checked again immediately before commit.
3. Unsaved-change policy is resolved explicitly by the caller.
4. The request reserves the commit transition.
5. SceneManager activates the candidate using its established API.
6. On success, the new scene generation/path and lifecycle events become visible.
7. On failure, the old scene remains valid and the request exposes a structured diagnostic.
8. Renderer-side resource finalization follows on its owning thread.

Never publish a partially constructed scene as active.

## 5. Required functional capabilities

### P0 — Correctness and lifecycle

- Explicit request lifecycle with documented legal transitions.
- Atomic cancellation-versus-commit decision.
- A real shutdown protocol: stop admission, cancel queued/in-flight work, drain or join safely, release candidates, then allow JobSystem shutdown.
- Explicit handling of loader destruction while work is outstanding.
- Explicit unsaved-scene policy: reject, prompt through caller, save, or discard only after caller authorization.
- Multiple request policy: latest-wins per client key, FIFO, or explicit independent requests.
- Terminal request retention limits and deterministic cleanup.
- No deadlocks when callbacks query status or publish lifecycle events.
- Exception-safe handling for worker submission, parser errors, allocation failures and activation errors.

### P1 — Scheduling and responsiveness

- Configurable request priority mapped to JobSystem priority.
- Bounded pending request count and memory budget.
- Back-pressure result when admission limits are reached.
- Fairness so background work cannot starve interactive scene-open requests.
- Per-frame commit budget and optional time budget, not only a count limit.
- Coalescing duplicate requests for the same canonical path/content revision.
- Stale-request cancellation by client/project/session key.
- Optional prefetch request class with lower priority.

### P1 — Real progress and diagnostics

Expose a stage enum such as:

- Queued
- OpeningFile
- Reading
- Decompressing
- Parsing
- Validating
- ResolvingDependencies
- BuildingCandidate
- PreparingCpuResources
- WaitingForCommit
- Committing
- FinalizingResources
- Completed
- Failed
- Cancelling
- Cancelled

Progress must be derived from measured work where the underlying reader/parser can provide reliable totals. When totals are unknown, report an indeterminate stage rather than inventing precision.

Recommended status fields:

- request ID and client/request key
- state and current stage
- progress mode: determinate / indeterminate
- completed and total bytes (when known)
- completed and total work units (when known)
- queue wait, read, parse, validate, dependency, commit and finalization durations
- source path and canonical content identity
- candidate scene ID and committed generation
- structured error code, message and recoverability
- cancellation requested / cancellation acknowledged
- memory estimates and resource budget usage

### P1 — Input validation and resilience

- Validate file existence, type, version and supported format before expensive work.
- Enforce maximum file and decompressed sizes.
- Enforce entity, component, string, nesting and dependency limits.
- Detect malformed, truncated and inconsistent data.
- Reject invalid identifiers, duplicate IDs and invalid references according to serializer policy.
- Protect against path traversal and unauthorized external references.
- Define symlink/reparse-point and canonical-path policy for supported platforms.
- Avoid unbounded allocations from attacker-controlled lengths.
- Distinguish IO, format, schema, semantic, dependency, resource-budget, cancellation and internal failures.
- Preserve the active scene on every pre-commit failure.
- Add fuzz/property tests around parsing boundaries in the serializer's owning module.

### P2 — Dependency and resource preparation

- Obtain a dependency plan from the existing scene dependency and asset-reference systems.
- Resolve asset references through the owning asset system.
- Allow CPU-only decoding/preparation on workers only when the owning resource system explicitly supports it.
- Return upload/finalization commands to the renderer owner thread.
- Report missing, optional and required dependencies distinctly.
- Define rollback/release for partially prepared resources.
- Avoid duplicating asset caches or dependency graphs.
- Keep activation independent from GPU completion only if the renderer has a safe placeholder/fallback contract; otherwise gate activation on the required resource readiness policy.

### P2 — Caching and reuse

- Cache only immutable, validated CPU-side artifacts unless the owning resource subsystem defines stronger guarantees.
- Key entries by canonical path plus content hash/version and relevant import options.
- Define memory budgets, eviction policy, invalidation and file-change detection.
- Prevent stale cache entries from bypassing validation/version checks.
- Make cache use observable and optional.
- Do not cache mutable active Scene instances as shared objects.

### P2 — Observability and tooling

- Structured log events with request ID and scene identity.
- Aggregate counters: requests, successes, failures, cancellations, cache hits, queue rejections.
- Histograms: queue wait, parse time, validation time, commit time, total latency.
- Peak candidate memory and prepared-resource bytes.
- Optional trace spans integrated with the engine diagnostics owner.
- A debug view in the editor may consume status/events, but UI belongs to the editor module.
- Diagnostics must not materially block worker threads.

## 6. Recommended public API evolution

Keep the API small and stable. Prefer request/config/result value types over a growing list of unrelated overloads.

Illustrative target shape (design sketch, not implemented API):

```cpp
struct SceneLoadOptions
{
    SceneLoadPriority priority = SceneLoadPriority::Interactive;
    SceneLoadPolicy policy = SceneLoadPolicy::Independent;
    std::string clientKey;
    SceneLoadLimits limits{};
    bool allowCache = true;
};

struct SceneLoadRequest
{
    std::uint64_t id = 0;
};

struct SceneLoadProgress
{
    SceneLoadState state{};
    SceneLoadStage stage{};
    ProgressMode mode = ProgressMode::Indeterminate;
    std::uint64_t completedBytes = 0;
    std::uint64_t totalBytes = 0;
    std::string message;
};

struct SceneLoadResult
{
    SceneLoadErrorCode code{};
    std::string message;
    std::string sceneId;
    std::uint64_t activatedGeneration = 0;
};

SceneLoadRequest Request(
    const std::filesystem::path& path,
    const SceneLoadOptions& options);

bool Cancel(SceneLoadRequest request);
bool GetProgress(SceneLoadRequest request, SceneLoadProgress& out) const;
bool GetResult(SceneLoadRequest request, SceneLoadResult& out) const;
std::size_t Pump(SceneManager& manager, const PumpBudget& budget);
void BeginShutdown();
bool IsDrained() const noexcept;
```

The sketch must be adapted to the existing naming conventions and JobSystem contracts. Do not add a second scheduler or an alternate SceneManager activation path.

## 7. Error model

Use stable machine-readable error codes with human-readable diagnostics. Suggested categories:

- `InvalidRequest`
- `AdmissionRejected`
- `FileNotFound`
- `FileAccessDenied`
- `UnsupportedFormat`
- `UnsupportedVersion`
- `InputLimitExceeded`
- `ReadFailure`
- `DecompressionFailure`
- `ParseFailure`
- `SchemaValidationFailure`
- `SemanticValidationFailure`
- `DependencyMissing`
- `DependencyCycle`
- `ResourceBudgetExceeded`
- `WorkerSubmissionFailure`
- `Cancelled`
- `Superseded`
- `ActivationRejected`
- `OutOfMemory`
- `InternalFailure`

Do not expose raw exception text as the only programmatic error contract. Preserve detailed diagnostic context in logs while keeping public messages safe and actionable.

## 8. Proposed module file structure

Add files only when their responsibilities are real and integrated. Avoid empty placeholders and parallel copies.

```text
AsyncSceneLoading/
├── CMakeLists.txt
├── README.md
├── include/
│   └── GPlatform/Scene/
│       ├── AsyncSceneLoader.hpp
│       ├── AsyncSceneLoadTypes.hpp
│       ├── AsyncSceneLoadOptions.hpp
│       ├── AsyncSceneLoadProgress.hpp
│       ├── AsyncSceneLoadDiagnostics.hpp
│       └── AsyncSceneLoadLimits.hpp
├── src/
│   ├── AsyncSceneLoader.cpp
│   ├── AsyncSceneLoadRequest.cpp
│   ├── AsyncSceneLoadScheduler.cpp
│   ├── AsyncSceneLoadPipeline.cpp
│   ├── AsyncSceneLoadValidation.cpp
│   └── AsyncSceneLoadDiagnostics.cpp
├── tests/
│   ├── AsyncSceneLoadingTests.cpp
│   ├── AsyncSceneLoadingConcurrencyTests.cpp
│   ├── AsyncSceneLoadingFailureTests.cpp
│   ├── AsyncSceneLoadingSecurityTests.cpp
│   ├── AsyncSceneLoadingStressTests.cpp
│   └── fixtures/
├── docs/
│   ├── ASYNC_SCENE_LOADING.md
│   └── PROFESSIONAL_ASYNC_SCENE_LOADING_ROADMAP.md
└── benchmarks/
    └── AsyncSceneLoadingBenchmarks.cpp
```

This is a proposed destination structure, not a statement that these files already exist. Keep the current header-only/interface-target arrangement until a source split is justified by implementation complexity and build architecture. If implementation is split into `src/`, update the CMake target and public include/install contracts in the same change.

## 9. Verification strategy and required test matrix

### 9.1 Functional tests

- Valid scene loads and activates.
- Empty SceneManager activates correctly.
- Existing scene remains active until successful commit.
- Invalid and missing files fail without changing active scene or generation.
- Scene path and clean/dirty state update only on successful activation.
- Status transitions are legal and terminal results remain queryable until released.
- Multiple requests follow the documented ordering/supersession policy.
- Repeated requests for identical content follow the cache/coalescing policy.

### 9.2 Concurrency and lifecycle tests

- Cancel while queued.
- Cancel during file read.
- Cancel during parse.
- Cancel during validation.
- Cancel after ready but before commit.
- Race cancellation against commit repeatedly.
- Verify exactly one outcome: Cancelled or Active; never both.
- Pump from the wrong thread is rejected.
- Multiple simultaneous Pump calls are serialized or explicitly rejected.
- Loader shutdown with queued and running jobs is safe.
- JobSystem shutdown ordering is enforced and documented.
- Status queries during activation/event callbacks do not deadlock.
- Forget terminal requests while workers are completing is safe.
- Request ID and registry boundary behavior is defined.

### 9.3 Security and resilience tests

- Empty, truncated and malformed files.
- Unsupported versions and unknown required data.
- Oversized file and decompressed payload.
- Excessive entities/components/dependencies/nesting.
- Duplicate IDs and broken references.
- Invalid paths, traversal attempts and unsupported external references.
- Allocation failure/resource budget exhaustion.
- Worker submission failure and unexpected exceptions.
- Corrupt dependency and partial resource-preparation rollback.

### 9.4 Stress and performance tests

- Many small requests.
- Several large requests.
- Mixed interactive and background requests.
- Queue saturation and admission rejection.
- Cancellation storms.
- Repeated open/close/replace cycles.
- Memory peak and post-completion memory reclamation.
- Cache hit/miss and invalidation behavior.
- Frame-time impact while Pump commits candidates.
- P50/P95/P99 queue wait and total load latency.

### 9.5 Test quality rules

- Use deterministic synchronization primitives/barriers rather than timing-only sleeps wherever possible.
- Avoid flaky tests that rely on a worker finishing within an arbitrary short interval.
- Test observable invariants, not private implementation details.
- Run under the supported compiler and sanitizer configurations.
- Keep test names and documentation aligned with actual CTest targets.
- Never report a build, test, benchmark or runtime result unless it was actually executed and its result observed.

## 10. Performance objectives

Set budgets from measured target hardware and representative scenes; do not invent universal millisecond targets before collecting a baseline.

Track at minimum:

- time from request to worker start
- file read throughput
- parse and validation throughput
- candidate construction time
- dependency resolution time
- queue wait and cancellation latency
- owner-thread commit duration
- renderer finalization duration
- peak transient memory
- total bytes read/decompressed/prepared
- frame-time spikes during activation

The main responsiveness objective is that expensive file parsing and CPU preparation do not block the SceneManager owner thread. The owner-thread commit must be bounded, measurable and designed to avoid unexpectedly large work.

## 11. Integration contracts with neighboring systems

| Neighbor | Contract |
|---|---|
| Level 1 JobSystem | Execute bounded background work; loader obeys its lifetime, priority and cancellation semantics |
| Level 3 SceneManager | Sole authority for final scene activation and lifecycle publication |
| Level 3 SceneSerializer / scene persistence | Own file format parsing, schema/version rules and serialization compatibility |
| Level 3 SceneDependencyGraph | Supply dependency ordering/validation; do not create a second graph |
| Level 2 AssetReferenceResolution / asset systems | Resolve asset identity and references through the owning APIs |
| Level 3 WorldStreaming | Own spatial/region streaming; integrate with this loader through a defined boundary |
| Level 3 SceneRuntimeSynchronization | Own synchronization of runtime scene state; do not duplicate replication/sync |
| Level 5 Renderer/resource systems | Own GPU creation, upload and destruction on the renderer thread |
| Level 10 Editor UI | Display progress, cancellation and errors; UI must not own loader internals |

Dependency direction must remain legal: Level 3 can consume lower-level public contracts, and same-level dependencies must remain acyclic. Higher levels may consume this module; this module must not depend on higher-level editor UI.

## 12. Phased implementation roadmap

### Phase 0 — Contract and correctness hardening (first)

- Make public headers self-contained.
- Define state transition table and invariants.
- Define request lifetime, terminal retention and shutdown/drain behavior.
- Reconcile README, module guide, root CMake and test names.
- Add tests for cancellation/commit races, wrong-thread Pump and shutdown.
- Define unsaved-scene replacement policy with the caller/SceneManager contract.

**Exit criteria:** no ambiguous ownership/lifetime rules; all lifecycle invariants covered by deterministic tests.

### Phase 1 — Production request management

- Add request options, client keys and explicit ordering/supersession policy.
- Add bounded admission, back-pressure and priority policy.
- Add terminal record retention limits.
- Add safe duplicate request coalescing where content identity is reliable.

**Exit criteria:** predictable behavior under many requests; bounded queue and registry growth.

### Phase 2 — Measured pipeline and diagnostics

- Introduce stage-level progress and indeterminate progress mode.
- Add structured error codes.
- Add stage timing and aggregate telemetry.
- Add diagnostic correlation IDs and useful logs.

**Exit criteria:** users and developers can determine what is loading, where time is spent, and why a request failed without misleading percentages.

### Phase 3 — Security and resource budgets

- Define and enforce load limits.
- Harden serializer integration and path policy.
- Add malformed/hostile input tests and fuzzing at the serializer boundary.
- Handle out-of-memory and partial failure safely.

**Exit criteria:** hostile or oversized input cannot cause unbounded work or replace the active scene on failure.

### Phase 4 — Dependencies and resource hand-off

- Integrate dependency planning and asset reference resolution.
- Add CPU-only preparation where supported by resource owners.
- Add renderer-thread upload/finalization queue contract.
- Add rollback and resource release semantics.

**Exit criteria:** a scene becomes usable with explicit required-resource readiness; no worker performs GPU operations.

### Phase 5 — Cache, prefetch and streaming integration

- Add validated immutable artifact caching with budgets/invalidation.
- Add optional low-priority prefetch.
- Integrate with WorldStreaming rather than reimplementing it.
- Measure memory and latency trade-offs.

**Exit criteria:** cache/prefetch improves measured workloads without stale data, unbounded memory, or ownership duplication.

### Phase 6 — Production qualification

- Run functional, concurrency, security, stress and performance suites.
- Validate representative small, medium and large scenes.
- Verify shutdown, recovery and repeated project switching.
- Publish measured baselines and known limitations.

**Exit criteria:** all release gates are evidence-backed and reproducible on supported toolchains.

## 13. Definition of done

The system is not production-qualified merely because a scene can be loaded in a worker thread.

A release candidate must satisfy all of the following:

- [ ] Clear API, state machine and ownership documentation.
- [ ] No worker access to live scene/editor/EventBus/renderer/GPU state.
- [ ] Atomic owner-thread activation with old-scene preservation on failure.
- [ ] Deterministic cancellation and shutdown/drain semantics.
- [ ] Bounded scheduling and explicit request ordering.
- [ ] Accurate or explicitly indeterminate progress.
- [ ] Structured errors and actionable diagnostics.
- [ ] Input and memory limits enforced at the correct owning layer.
- [ ] Dependency/resource hand-off uses owning systems.
- [ ] Terminal request and cache memory are bounded.
- [ ] Functional, concurrency, security and stress tests pass.
- [ ] Benchmarks are measured on representative target hardware.
- [ ] Documentation matches actual implementation and CTest registration.
- [ ] No stubs, fake progress, unintegrated APIs or unsupported completion claims.

## 14. Mandatory engineering rules for future changes

1. Keep this module's single authoritative implementation under this directory.
2. Reuse JobSystem, SceneManager, serializer, dependency and asset systems; do not fork their responsibilities.
3. Never activate a candidate from a worker thread.
4. Never mutate the active scene during parsing or validation.
5. Never create or destroy GPU resources from worker threads.
6. Never silently discard unsaved scene changes.
7. Never expose fabricated progress as measured progress.
8. Every new public state/API must have documented semantics and tests.
9. Every failure path must preserve the currently active scene unless a successful activation transaction has completed.
10. Distinguish implemented, partial, planned and unverified features in all reports.
11. Do not add placeholder files or claim an API is integrated unless real call sites use it.
12. Preserve Level 3 dependency direction and same-level acyclic contracts.

## 15. Current maturity statement

**Current assessment:** the module has a meaningful asynchronous preparation and owner-thread activation foundation, with a dedicated API, documentation and integration test target. It is not yet demonstrated by the inspected files to be a complete production streaming/resource pipeline.

**Highest-priority work:** lifecycle/shutdown correctness, deterministic race tests, bounded request policy, truthful stage progress, structured diagnostics, and security/resource budgets. These should precede caching, prefetch and advanced streaming integration.

This assessment describes source evidence inspected for this document. It does not claim that builds, tests, benchmarks, runtime behavior or visual validation were executed as part of writing this roadmap.
