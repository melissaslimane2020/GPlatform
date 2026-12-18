# Scene Runtime Synchronization — Master Architecture, Audit & Production Roadmap

**System:** GPlatform System 32  
**Level:** Level 3 — 3D World and Scenes  
**Canonical module:** `Levels/Level_3_3D_World_and_Scenes/SceneRuntimeSynchronization/`  
**Status of this document:** Target architecture and requirements specification; not a claim that every requirement is implemented.  
**Language:** English technical specification (the system's implementation identifiers and existing documentation are English).

---

## 1. Executive purpose

Scene Runtime Synchronization (SRS) is the scene-to-runtime change-dispatch boundary. It observes authoritative changes produced by the active ECS World and delivers coherent full or incremental synchronization work to registered runtime consumers.

Its purpose is to prevent runtime subsystems from independently polling or reconstructing scene state, while preserving clear ownership boundaries, scene-generation safety, consumer-specific acknowledgement, recovery after failures, and measurable runtime behavior.

SRS is not:
- The owner of ECS, World, SceneManager, scene serialization, or scene loading.
- A replacement for `WorldStateSynchronization`; cross-thread world mutations must still be committed on the ECS-owning thread by that system.
- A renderer, physics engine, audio engine, animation engine, or GPU resource manager.
- A network replication protocol. Network replication may consume a deliberately designed export contract later, but must not assume the local ECS journal is a wire protocol.
- A guarantee that every backend is already integrated merely because it can register as a consumer.

## 2. Existing repository audit (main branch snapshot inspected for this document)

The module currently contains:

| Existing path | Observed role |
|---|---|
| `README.md` | Module authority, responsibilities, ownership boundaries, layout |
| `CMakeLists.txt` | Adds the module include path to `GPlatformRuntime`; registers an opt-in focused test |
| `include/GPlatform/Scene/SceneRuntimeSynchronization.hpp` | Header-only coordinator, public context/stats, consumer registration, scheduler hooks, dispatch |
| `docs/SCENE_RUNTIME_SYNCHRONIZATION.md` | Current runtime integration, guarantees, boundaries, verification note |
| `tests/SceneRuntimeSynchronizationTests.cpp` | Focused integration test for initial full sync, incremental transform change, retry, scene replacement, stats and unregister |

### 2.1 Behavior visible in the current implementation

- Consumers are registered by unique non-empty name and callback.
- Every consumer has its own journal cursor and scene generation.
- First delivery and generation changes request full resynchronization.
- Incremental changes are obtained through `World::ReadChangesSince`.
- An incomplete journal range falls back to full resynchronization.
- A failed callback does not advance that consumer's cursor; the callback is retried on a later scheduler update.
- Successful consumers can advance independently; journal acknowledgement is bounded by the minimum acknowledged cursor when all consumers are initialized on the active generation.
- The coordinator can register with a `SystemScheduler` and either a `SceneManager` or a directly owned runtime `Scene`.
- Dispatch checks the world identity and enforces a single owner thread for the coordinator.
- Registration changes during dispatch and recursive dispatch are rejected.
- Statistics currently include frames, delivered batches, delivered changes, full resynchronizations, consumer failures and consumer count.
- The current documented runtime integration uses `GameSessionController` and `RuntimeSceneSynchronizedEvent`.

### 2.2 Important current limitations and risks

These are audit findings or items that require verification—not claims that a production failure has already been observed.

1. **Header-only concentration:** API, policy, lifecycle and dispatch implementation are concentrated in one public header. This increases compile-time coupling and makes future policy/testing boundaries harder to maintain.
2. **Synchronous callbacks:** callbacks run synchronously on the scheduler/world-owning thread. A slow consumer can increase frame time even though exceptions are isolated.
3. **No explicit bounded backpressure policy:** per-consumer cursors preserve retry windows, but a permanently slow consumer can retain journal history. The module needs an explicit capacity/retention and recovery policy coordinated with the journal owner.
4. **Full-resync snapshot contract:** the current callback receives the World and a full-resync flag/cursor. A consistent immutable snapshot abstraction and its lifetime/version semantics are not defined by this module yet.
5. **No explicit delivery envelope identity:** scene generation and frame exist, but a stable batch ID, journal epoch, schema/version contract and per-consumer delivery diagnostics should be formalized.
6. **No cancellation/deadline contract:** callbacks have no cancellation token, time budget, or explicit slow-consumer outcome.
7. **Threading is deliberately narrow:** the coordinator enforces one owner thread; it is not a general concurrent registration/dispatch service. This must remain explicit unless a future design introduces safe command marshalling.
8. **Statistics access is owner-thread oriented:** the existing documentation says `Stats()` is intended to be queried on the scheduler owner thread. No lock-free or cross-thread snapshot guarantee is currently provided.
9. **Lifecycle needs stronger ownership tooling:** scheduler callbacks capture references. The caller must unregister before destroying the coordinator, scene or scheduler. An RAII subscription/registration handle would reduce misuse.
10. **Observability is basic:** no latency histograms, per-consumer lag, retry counts per consumer, journal high-water mark, overflow count, or trace correlation are currently specified.
11. **Test coverage is narrow:** the current test is a focused integration test, not a comprehensive concurrency, stress, property, fuzz, performance or lifecycle suite.
12. **Backend integration is incomplete by design:** renderer, physics and audio synchronization remain their own responsibilities. A synchronization event is an extension point, not proof of backend completion.
13. **Build/runtime verification is not established by the inspected module documentation:** the current verification note explicitly does not claim a successful Windows/MSVC build or test run. Re-verify with actual tool output before changing that status.

## 3. Responsibility and ownership contract

### SRS owns
- Consumer registration identity and dispatch lifecycle.
- Full-versus-incremental delivery decisions based on generation and journal completeness.
- Per-consumer acknowledgement state.
- Retry behavior and dispatch-level diagnostics.
- A stable synchronization context contract.
- Scheduler integration for the owning World thread.
- The documented event/consumer extension boundary.

### SRS consumes
- Authoritative World change-journal records and cursors.
- Scene ID and scene generation from the scene/session owner.
- Scheduler lifecycle and owner-thread guarantees.
- Immutable snapshots or snapshot-building APIs supplied by the World/ECS layer when available.

### SRS must not own
- World mutation or ECS component storage.
- Cross-thread command application (owned by `WorldStateSynchronization`).
- Scene creation/destruction and active-scene selection (owned by `SceneManager` / session lifecycle).
- GPU calls, renderer resource lifetime, physics stepping or audio device calls.
- Persistent scene file formats or network packet formats.

### Dependency direction
- Level 3 may depend on lower levels and documented same-level public contracts.
- Same-level dependencies must remain acyclic.
- Lower levels must never depend upward on this Level 3 module.
- Consumers integrate through public APIs/events; they must not include private implementation details.
- This module remains the sole authoritative home for SRS-specific code, tests and documentation.

## 4. Target architecture

Adopt three logical layers while keeping the implementation appropriately small.

### A. Change Source Layer
- World change journal adapter.
- Scene identity and generation provider.
- Stable entity/component identity and journal epoch.
- Immutable, versioned full snapshot contract.
- Explicit completeness/retention metadata.

### B. Synchronization Core
- Change collection and validation.
- Full/incremental policy.
- Per-consumer cursor and acknowledgement.
- Delivery envelope and monotonic sequence validation.
- Retry and idempotency contract.
- Backpressure and bounded-retention policy.
- Owner-thread dispatch and lifecycle.
- Metrics, diagnostics and tracing hooks.

### C. Consumer Integration Layer
- Runtime event bridge.
- Renderer adapter (CPU-side preparation on permitted threads; GPU work marshalled to graphics-context owner thread).
- Physics adapter (respect physics-world ownership and step boundaries).
- Audio adapter (respect audio engine command/update boundary).
- Animation adapter.
- Editor/inspection adapter.
- Optional export adapter for networking/replay, only after a separate stable serialization contract exists.

### Required flow

1. The ECS owner thread applies authoritative world mutations.
2. The World journal records observable changes with monotonic sequence/cursor information.
3. SRS validates active World identity, scene ID, generation and journal epoch.
4. Each consumer independently receives either a consistent full snapshot request or a complete incremental range.
5. A consumer acknowledges only after its defined acceptance/commit point.
6. Failures preserve that consumer's retry position; successful consumers do not get rolled back.
7. The journal owner reclaims only data that is safe to reclaim under its documented retention contract.
8. Backend-specific work is dispatched through that backend's own thread/queue contract.

## 5. Mandatory correctness contracts

### 5.1 Identity and versioning
- Every delivery must identify at least: scene ID, scene generation, World identity/epoch, frame or tick, journal range start/end, and delivery/batch identity.
- Generations and sequence numbers are monotonic within their defined scope; overflow behavior must be explicit and tested.
- A generation change invalidates old entity handles and all consumer-derived caches.
- A stale generation or stale journal epoch must never be silently applied.
- Entity identity must not rely on a recycled numeric ID alone; use generation-aware handles or the project's canonical stable identity.

### 5.2 Full synchronization
- Full sync must be based on a coherent snapshot captured at a known World version.
- Snapshot version and journal cursor must describe the same logical boundary; otherwise changes can be lost between snapshot capture and cursor assignment.
- Snapshot ownership and lifetime must be explicit (immutable shared snapshot, owned value, or another documented safe form).
- A consumer must replace/rebuild its derived state atomically where practical, then acknowledge the snapshot version.
- If snapshot creation fails, the consumer must not acknowledge the new generation.

### 5.3 Incremental synchronization
- Batches must be complete, ordered and bounded by explicit start/end sequence numbers.
- Define semantics for entity create, component add/update/remove, entity destroy, hierarchy changes and scene-level metadata.
- Define whether multiple changes to one entity/component are coalesced; if coalesced, preserve final-state correctness and required ordering.
- Direct component mutation must pass through an observable API or explicitly mark the component changed. Raw pointer/reference mutation cannot be assumed observable.
- Journal truncation, epoch reset or cursor expiry must force full resynchronization, never partial silent recovery.

### 5.4 Delivery and acknowledgement
- Delivery is at-least-once unless a stronger guarantee is proven and documented.
- Consumers must be idempotent using delivery identity or equivalent version checks.
- Acknowledge only after the consumer's declared acceptance point; distinguish accepted, applied and committed if those are different.
- A callback that partially applies work and then fails must be safe to retry.
- Consumer removal must update journal retention accounting safely.
- A newly registered consumer must receive a full synchronization before incremental delivery.
- Registration/unregistration during dispatch must be rejected or marshalled to a safe owner-thread command queue.

### 5.5 Threading and lifecycle
- Document the owning thread for coordinator, World, scheduler and each consumer.
- Do not hold internal locks while invoking external callbacks.
- Do not block the render thread waiting for a worker that may need the render thread.
- Do not perform GPU operations from the ECS thread unless it is also the graphics-context owner thread.
- Unregister scheduler callbacks before destroying referenced objects.
- Prefer RAII registration handles with explicit, safe teardown semantics.
- Shutdown must stop new dispatch, unregister callbacks, resolve/cancel pending work, release snapshots and then permit World destruction.
- If cross-thread APIs are later introduced, marshal commands to the owner thread; do not make current containers accidentally concurrent.

### 5.6 Backpressure and retention
- Define maximum journal retention by bytes and/or records at the journal owner.
- Track per-consumer lag and high-water marks.
- Define policies for slow consumers: bounded retry, consumer suspension, forced full resync, or explicit disconnection. Policy must be configurable and observable.
- Never silently drop required changes while keeping the consumer cursor apparently current.
- Ensure a failed or abandoned consumer cannot retain unbounded history forever.
- Make overflow and forced-resync events visible in metrics and logs.

## 6. Proposed module file structure

The following is the recommended target layout. These are proposed additions, not a statement that these files already exist. Introduce files when their corresponding implementation is real; avoid empty placeholder files.

```text
SceneRuntimeSynchronization/
├── CMakeLists.txt
├── README.md
├── include/
│   └── GPlatform/
│       └── Scene/
│           ├── SceneRuntimeSynchronization.hpp       # stable public facade
│           ├── SceneRuntimeSyncTypes.hpp              # IDs, versions, context, result, stats
│           ├── SceneRuntimeSyncConsumer.hpp           # consumer contract and capabilities
│           ├── SceneRuntimeSyncSubscription.hpp       # RAII registration handle
│           └── SceneRuntimeSyncPolicy.hpp              # policy/configuration types
├── src/
│   ├── SceneRuntimeSynchronization.cpp                # coordinator implementation
│   ├── SceneRuntimeSyncDispatcher.cpp                  # ordered dispatch and acknowledgement
│   ├── SceneRuntimeSyncRecovery.cpp                    # retry, gap detection, full-resync flow
│   └── SceneRuntimeSyncDiagnostics.cpp                 # metrics and diagnostic snapshots
├── tests/
│   ├── SceneRuntimeSynchronizationTests.cpp            # retain and expand integration test
│   ├── SceneRuntimeSyncDeliveryTests.cpp               # ordering, ack, retry, idempotency
│   ├── SceneRuntimeSyncLifecycleTests.cpp              # register/unregister/shutdown/scene swap
│   ├── SceneRuntimeSyncSnapshotTests.cpp               # snapshot/journal boundary correctness
│   ├── SceneRuntimeSyncBackpressureTests.cpp            # lag, retention, forced resync
│   └── SceneRuntimeSyncStressTests.cpp                 # high entity/consumer/change volume
├── benchmarks/
│   ├── CMakeLists.txt
│   └── SceneRuntimeSynchronizationBenchmarks.cpp       # opt-in benchmarks; no timing assertions in unit tests
└── docs/
    ├── SCENE_RUNTIME_SYNCHRONIZATION.md                # current API and guarantees
    ├── SCENE_RUNTIME_SYNCHRONIZATION_MASTER_PLAN.md    # this specification
    ├── DELIVERY_AND_RECOVERY.md                         # delivery, retries and backpressure
    ├── THREADING_AND_LIFECYCLE.md                       # ownership, affinity and shutdown
    ├── PERFORMANCE_AND_BENCHMARKS.md                    # metrics, workloads and budgets
    ├── INTEGRATION_CONTRACTS.md                          # renderer/physics/audio/editor contracts
    └── ADR/
        ├── 0001-synchronous-owner-thread-dispatch.md
        ├── 0002-full-snapshot-version-boundary.md
        └── 0003-journal-retention-and-backpressure.md
```

Do not split the current header into all these files mechanically. First define contracts and tests; then extract only meaningful implementation units. A small, cohesive module is better than artificial fragmentation.

## 7. Consumer integration requirements

Each adapter must be owned by its subsystem and must document its own acceptance/commit point.

| Consumer | Required behavior | Must remain owned by |
|---|---|---|
| Renderer | Consume scene revisions; prepare CPU-side render data; marshal GPU upload/destruction to graphics-context owner thread; invalidate stale generation resources | Rendering system |
| Physics | Apply scene/entity/component changes at a safe physics boundary; distinguish structural changes from per-step state | Physics system |
| Audio | Update emitter/listener state through audio engine's supported command/update path | Audio system |
| Animation | Invalidate or update animation bindings and derived pose state using versioned entity identity | Animation system |
| Editor | Observe runtime changes without mutating the authoritative play World accidentally | Editor/runtime bridge |
| Scripting | Deliver ordered lifecycle/change notifications; define script callback failure isolation | Scripting runtime |
| Networking (future) | Map selected authoritative state into a versioned, validated network schema; never serialize raw journal internals | Networking system |

No adapter is complete until it has real call sites, correct lifecycle registration, tests and documented thread/ownership behavior. A type, event or placeholder callback alone is not integration.

## 8. Performance and scalability requirements

Measure before optimizing. Establish reproducible workloads for:
- Empty/no-change frames.
- One changed entity/component.
- Many changes concentrated on a few entities.
- Broad changes across many entities.
- Scene switch and full resynchronization.
- Many consumers with different processing speeds.
- One failing or stalled consumer.
- Journal retention pressure and forced full resync.
- Large scenes representative of desktop and Android targets.

Record at least:
- Dispatch total time and per-consumer callback time (p50/p95/p99).
- Changes and batches delivered per frame/tick.
- Per-consumer cursor lag and oldest retained sequence.
- Journal bytes/records retained and high-water mark.
- Full-resync count, retry count, failures and forced-resync count.
- Snapshot capture time and bytes.
- Allocations/bytes copied per dispatch where measurable.
- Frame-time impact on the owning scheduler.

Performance rules:
- No-change frames should avoid unnecessary allocations and callback invocations.
- Prefer bounded reusable storage where profiling justifies it.
- Coalesce only when semantics remain correct.
- Keep full snapshot creation out of latency-sensitive paths where possible, while preserving a coherent version boundary.
- Do not add worker threads or lock-free structures without profiling and a proven ownership model.
- Establish target budgets per platform after measuring baseline hardware; do not claim arbitrary performance targets as achieved.

## 9. Required verification suite

### Unit and contract tests
- Unique/empty consumer name validation.
- Empty callback rejection.
- Initial full synchronization.
- Incremental create/add/update/remove/destroy ordering.
- Independent consumer cursors.
- Retry after throw before any side effect.
- Retry after partial side effect (idempotency).
- Journal gap/incomplete range forces full sync.
- Scene ID or generation change invalidates old state.
- Old generation delivery is rejected.
- Consumer registration/unregistration lifecycle.
- Callback attempts to mutate registration during dispatch.
- Recursive dispatch rejection.
- Wrong-thread dispatch rejection.
- Scheduler unregister before object destruction.
- Empty consumer set and journal reclamation semantics.
- Cursor/version overflow handling.
- Snapshot and journal boundary race simulation.
- Backpressure and slow/abandoned consumer policy.
- Exception diagnostics do not hide failures.

### Integration tests
- `GameSessionController` start, stop, restart and scene replacement.
- Runtime event payload consistency and ordering.
- `WorldStateSynchronization` commits before SRS observes the resulting journal.
- Renderer/physics/audio adapters use their own safe thread/step boundaries.
- Editor preview and runtime play scene remain isolated as intended.

### Stress, property and robustness tests
- Many entities, components, consumers and journal records.
- Randomized create/update/remove sequences with a reference-model comparison.
- Repeated scene swaps during load.
- Repeated callback failures and recovery.
- Long-running soak test with bounded memory.
- ThreadSanitizer/AddressSanitizer/UndefinedBehaviorSanitizer where supported by the toolchain.
- Deterministic reproduction seed for randomized tests.

### Platform/build verification
- Build the owning target with the supported Windows/MSVC configuration.
- Build/test supported non-Windows desktop configurations where available.
- Verify Android-facing integration at the project-supported build layer; do not assume desktop success proves Android correctness.
- Run opt-in CTest target and record exact command, configuration and result.
- Do not report tests/builds as passed unless they were actually executed and their output inspected.

## 10. Diagnostics and observability

Expose an immutable diagnostics snapshot suitable for tools/telemetry, including:
- Active scene ID, generation and World/journal epoch.
- Current frame/tick and latest journal sequence.
- Registered consumer names/IDs and health state.
- Per-consumer acknowledged sequence, lag, last success, last failure and retry count.
- Full-resync reason (initial registration, scene generation change, journal gap, retention overflow, explicit request).
- Dispatch and callback duration.
- Journal retention usage and high-water mark.
- Last error category/message in a bounded diagnostic representation.

Logging must be rate-limited for repeated failures. Diagnostics must not call user callbacks, mutate the World, or introduce blocking work into the scheduler.

## 11. API design direction

Keep the public facade narrow. Prefer explicit types and result values over hidden global behavior.

Candidate concepts (names are illustrative and must be reconciled with existing GPlatform conventions):
- `SceneRuntimeSyncContext`: scene identity, generation, World epoch, frame/tick, batch ID and journal range.
- `SceneRuntimeSyncResult`: accepted/applied/retryable/permanent-failure outcome, error category and acknowledgement boundary.
- `SceneRuntimeSyncConsumerDescriptor`: stable name, capabilities, delivery mode and policy.
- `SceneRuntimeSyncSubscription`: move-only RAII handle for safe unregistration.
- `SceneRuntimeSyncSnapshot`: immutable snapshot plus matching version/cursor.
- `SceneRuntimeSyncDiagnostics`: immutable metrics/health snapshot.
- `SceneRuntimeSyncPolicy`: retention, retry and backpressure configuration.

Do not introduce asynchronous callbacks until cancellation, ownership, completion, shutdown and acknowledgement semantics are designed together. Synchronous owner-thread dispatch is a valid initial policy if its latency is measured and slow consumers are observable.

## 12. Phased implementation roadmap

### Phase 0 — Contract and correctness audit
- Trace the actual World journal API and acknowledgement semantics.
- Trace all SRS call sites and `GameSessionController` lifetime.
- Verify scene generation changes on every relevant replacement/restart.
- Specify snapshot/version boundary and consumer acknowledgement semantics.
- Document current synchronous owner-thread limitation.
- Add tests for every confirmed correctness gap before refactoring.

**Exit gate:** written contracts and regression tests exist; no unverified claim is presented as implemented.

### Phase 1 — API and lifecycle hardening
- Introduce explicit types and a narrow public facade.
- Add move-only RAII subscription with safe owner-thread teardown.
- Make scheduler registration lifetime explicit.
- Add batch identity, World/journal epoch and version range.
- Define consumer result and acknowledgement point.
- Ensure no internal lock is held while external code runs.

**Exit gate:** lifecycle and ordering tests pass on the supported build configuration.

### Phase 2 — Snapshot and recovery correctness
- Implement a coherent immutable full-snapshot contract with matching journal cursor.
- Define retry/idempotency behavior for partial callback failure.
- Add explicit gap/epoch-reset recovery.
- Add stale-generation and stale-batch rejection.
- Add cancellation and shutdown behavior if asynchronous work is introduced.

**Exit gate:** snapshot-boundary, recovery and scene-replacement tests pass.

### Phase 3 — Bounded backpressure and diagnostics
- Coordinate retention limits with the World journal owner.
- Add per-consumer lag, retry and health metrics.
- Implement configurable slow-consumer policy.
- Add rate-limited diagnostic logging and immutable metrics snapshots.

**Exit gate:** stress tests prove bounded memory and observable recovery; no required change is silently dropped.

### Phase 4 — Backend adapters
- Integrate renderer, physics, audio and animation separately.
- Respect graphics-context, physics-step and audio-engine thread ownership.
- Add adapter-specific tests and teardown checks.
- Keep SRS independent of backend implementation details.

**Exit gate:** each adapter has real production call sites and integration evidence.

### Phase 5 — Performance and release hardening
- Add reproducible benchmarks and platform baselines.
- Profile no-change, incremental, full-sync and slow-consumer workloads.
- Optimize only measured bottlenecks.
- Run supported build/test matrix, sanitizers and soak tests.
- Publish compatibility, limitations and migration notes.

**Exit gate:** measured budgets, bounded memory, clean lifecycle, passing supported verification, and truthful release status.

## 13. Acceptance criteria for production readiness

SRS must not be labelled production-ready until all applicable criteria are evidenced:

- [ ] One authoritative module and no duplicate implementation.
- [ ] Documented ownership and acyclic dependency direction.
- [ ] Coherent full snapshot tied to a precise journal version.
- [ ] Complete ordered incremental ranges and gap detection.
- [ ] Independent consumer acknowledgement and idempotent retry.
- [ ] Explicit bounded journal retention/backpressure policy.
- [ ] Generation/epoch/stale-handle protection.
- [ ] Safe scheduler registration, unregistration and shutdown.
- [ ] Thread-affinity documented and enforced.
- [ ] Renderer/physics/audio adapters integrated only where actually implemented.
- [ ] Per-consumer health, lag, retry and latency diagnostics.
- [ ] Unit, integration, lifecycle, stress and performance tests.
- [ ] Supported platform build/test evidence recorded.
- [ ] No placeholders represented as completed features.
- [ ] No build, runtime, performance or visual validation claim without actual evidence.

## 14. Repository and change-management constraints

These constraints are mandatory for work on this GPlatform repository:

1. Official repository: `https://github.com/melissaslimane2020/GPlatform`.
2. All changes must be committed directly to `main`.
3. Never create, switch to, push to, or merge from another branch.
4. After any push/commit update, do not run, trigger, re-run or dispatch GitHub Actions or any workflow. The repository owner starts workflows manually.
5. Do not claim implementation unless code is integrated and called by real production paths.
6. Do not add fake stubs/placeholders to make a feature appear complete.
7. Do not claim builds, tests, runtime behavior, performance or visual validation unless actually executed and verified.
8. Keep this module as the sole authoritative home for SRS-owned source, tests and documentation. Other systems may call its public API but must not maintain duplicate SRS implementations.
9. Preserve existing working behavior and inspect dependency impact before changing public contracts.
10. Prefer a source-code fix with direct verification over a workflow-only response.

## 15. Final engineering recommendation

The strongest path is **correctness first, bounded delivery second, real backend integration third, measured optimization fourth**.

Do not begin by adding a large asynchronous job system or many disconnected files. First prove the journal/snapshot version boundary, retry idempotency, consumer lifetime and retention policy. Then extract the implementation from the header, add diagnostics and tests, and integrate each backend through its own ownership boundary.

The current module is a useful synchronization coordinator foundation. It is not yet evidence of a complete production-grade scene synchronization platform. Production status must be earned through implementation, integration, tests and measurements—not documentation or API surface alone.
