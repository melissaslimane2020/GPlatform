# SceneDiagnosticsAdapter.cpp — Scene Entity Diagnostics Integration Contract

## 1. Purpose

`SceneDiagnosticsAdapter.cpp` is the Level 1 Foundation integration point that publishes a scene/world entity-population measurement into the central GPlatform diagnostics metric registry.

Its responsibility is deliberately narrow: accept an entity count that has already been obtained by the owning scene/world subsystem, and publish that value as the `scene.entities` gauge. It is an adapter at a domain boundary, not a scene manager, world inspector, entity registry, event processor, or second source of scene state.

This document defines the intended architectural contract, semantics, safety requirements, integration rules, and acceptance criteria for this translation unit. Requirements described as **MUST**, **MUST NOT**, **SHOULD**, or **MAY** are normative design requirements; they are not proof that the current implementation already satisfies them.

## 2. Architectural placement and ownership

The file belongs to:

`Levels/Level_1_Foundation/LoggingDiagnostics/integrations/SceneDiagnosticsAdapter.cpp`

The ownership boundary is:

- **Level 3 — World and Scene** owns the authoritative World and Scene models, entity identity, entity storage, mutation rules, and their lifecycles.
- **Level 1 — LoggingDiagnostics** owns the diagnostics metric registry and the implementation of this adapter.
- A Level 3 caller obtains a valid entity count from its authoritative World/Scene state and passes the value through the public diagnostics integration contract.
- The adapter publishes the supplied value. It does not discover, enumerate, mutate, retain, or own scene entities.

The domain ownership contract explicitly assigns World and Scene data and lifecycle to Level 3. Level 1 supplies foundational diagnostics and must not acquire ownership of higher-level scene state. The adapter therefore depends on the scalar count contract, not on Level 3 implementation headers.

### 2.1 Dependency direction

The intended dependency direction is:

```text
Level 3 ECSWorld / SceneManager
    |  obtains a valid count from the authoritative scene/world
    v
GPlatform::Diagnostics::Integrations::RecordSceneEntities(count)
    |
    v
Level 1 LoggingDiagnostics / SceneDiagnosticsAdapter.cpp
    |
    v
DiagnosticsService::Instance().Metrics()
    |
    v
MetricRegistry -> Gauge("scene.entities")
```

The adapter MUST NOT include or depend on `World.hpp`, `Scene.hpp`, `SceneManager.hpp`, editor UI, renderer, or runtime-session implementation headers merely to obtain a count. This preserves the dependency direction and prevents Level 1 from becoming coupled to Level 3's internal representation.

## 3. Public contract

The public declaration belongs in:

`include/GPlatform/Diagnostics/Integrations.hpp`

The intended function signature is:

```cpp
void RecordSceneEntities(std::uint64_t count);
```

It is part of:

`GPlatform::Diagnostics::Integrations`

The umbrella header `GPlatform/Diagnostics/Diagnostics.hpp` exposes `Integrations.hpp`, so consumers should use the published diagnostics interface rather than declare the function locally or reproduce its implementation.

### 3.1 Input meaning

- `count` is an absolute entity-population sample, not a delta.
- The value is the number of entities in the reporting scope at the time the owning subsystem sampled it.
- The count must come from the authoritative Level 3 model, not from a cached approximation maintained by the adapter.
- The value is unsigned; a negative or sentinel value must never be encoded through a cast.
- The adapter must not infer entity count from component count, archetype count, renderable count, actor count, or event volume. Those are different measurements.

The Level 3 `World` contract exposes `EntityCount()` as the direct count of entities held by that World. A caller may pass that result after obtaining it at a point where reading the World is valid under its ownership and synchronization rules.

### 3.2 Gauge semantics

The metric name is:

```text
scene.entities
```

It is a **Gauge** because the population can increase and decrease as entities are created, destroyed, loaded, unloaded, or replaced. It is not a Counter: incrementing it for every creation without decrementing on every destruction would produce a cumulative event count, not a current population.

The published value MUST represent the latest valid absolute sample for its defined reporting scope. Repeated calls replace the previous gauge value. A lower value is valid and must not be treated as a regression or reset error.

### 3.3 Reporting scope and multiple worlds

The current function accepts only a count. It carries no scene ID, world ID, project ID, session ID, or metric labels. Consequently, the current contract cannot distinguish concurrent worlds.

Until the public API is deliberately extended, callers MUST establish one unambiguous reporting scope for `scene.entities` (for example, the designated active scene/world). They MUST NOT call the function successively for several independent worlds and then interpret the final gauge as a total or as a per-world series: the last update would overwrite the preceding value.

If product requirements need per-world or per-scene visibility, the correct evolution is a separately reviewed, explicitly scoped metric contract with stable identity, bounded cardinality, lifecycle semantics, and tests. It is not acceptable to encode arbitrary world identifiers into unbounded metric names or to silently change the meaning of the existing metric.

When the designated reporting scope has no active scene/world, its owner SHOULD publish zero or an explicitly defined unavailable-state representation through a future typed contract. It must not leave a stale positive population that appears to describe a currently active scene.

## 4. Data flow and execution boundary

A correct integration follows this sequence:

1. The Level 3 owner reaches a safe observation point after the relevant scene/world state is consistent.
2. It obtains the entity count from the authoritative World/Scene owner.
3. It releases any world or scene lock before invoking the diagnostics adapter, unless the owner contract explicitly proves that doing so is safe.
4. It calls `RecordSceneEntities(count)`.
5. The adapter obtains the central diagnostics service's metric registry, obtains the named gauge, and sets its absolute value.
6. Diagnostics consumers read the metric through the diagnostics snapshot/export mechanisms; they do not query the scene through this adapter.

The adapter MUST NOT trigger scene loading, scene saving, entity enumeration, component traversal, renderer synchronization, or any mutation of the World. Publishing diagnostics must be observational only.

### 4.1 Sampling policy

The adapter should be called at a deliberate sampling boundary, such as after a completed scene load, after a committed structural update, at a periodic telemetry interval, or when the active reporting scope changes.

It SHOULD NOT be called once per entity creation/destruction if the caller can publish a coherent aggregate sample at a safer boundary. It MUST NOT turn a high-frequency entity mutation path into repeated metric-registry lookups and map operations.

The sampling cadence is owned by the Level 3 integration point or its orchestration owner. This translation unit must not create a timer, worker thread, event subscription, polling loop, or independent scheduler.

### 4.2 Snapshot consistency

The entity count must be read according to the World/Scene thread-safety contract. A diagnostics adapter cannot make an unsafe concurrent read safe.

If the owning World is being mutated concurrently and its count accessor is not synchronized for concurrent access, the caller must sample on the owning thread or use an owner-provided consistent snapshot. The adapter should receive a completed scalar sample, not a live reference to mutable scene data.

## 5. Metric registry interaction

The central implementation is accessed through:

```cpp
DiagnosticsService::Instance().Metrics()
```

The expected publication operation is conceptually:

```cpp
auto gauge = DiagnosticsService::Instance()
                 .Metrics()
                 .GetGauge("scene.entities");

gauge->Set(static_cast<double>(count));
```

This is an architectural illustration of the contract, not a requirement to duplicate this code at call sites.

The adapter MUST use the central `MetricRegistry`. It MUST NOT create a private registry, local counter, second telemetry service, or parallel metrics cache.

### 5.1 Value conversion

The current metric value type is `double`, while the public adapter input is `std::uint64_t`. The conversion is suitable for ordinary scene populations, but binary floating-point cannot represent every integer exactly above (2^{53}).

The adapter documentation and tests must not promise exact integer round-tripping for values outside the exact-integer range of the metric representation. If exact counts at larger magnitudes become a real requirement, the diagnostics metric model must gain an integer-preserving representation rather than relying on an undocumented floating-point assumption.

### 5.2 Registry and gauge concurrency

The metric registry owns gauge lookup/creation, and the Gauge owns its current value. The adapter must not retain a raw pointer or reference to registry internals.

The registry's lookup may involve synchronization and lazy allocation. Gauge publication is therefore not a hard-real-time or allocation-free guarantee. Callers must not invoke it from audio callbacks, renderer-critical callbacks, or other execution contexts that forbid locks or allocation.

Concurrent calls may be memory-safe at the registry/gauge layer, but they do not establish correct ordering of scene samples. If several producers publish values for the same reporting scope, an older sample may overwrite a newer sample. The integration owner should serialize sampling or otherwise establish an ordering rule.

## 6. Responsibilities

The adapter MUST:

- expose only the diagnostics integration operation assigned to it;
- publish the supplied absolute entity count to the canonical `scene.entities` gauge;
- use the singleton diagnostics service and its metric registry;
- remain independent of Level 3 implementation types;
- preserve the distinction between a gauge and a cumulative counter;
- avoid owning or retaining scene/world data;
- avoid changing scene state or affecting scene lifecycle;
- remain small, deterministic in its control flow, and straightforward to test;
- document any limitations arising from the public API's lack of scope identity or explicit failure result.

The adapter MUST NOT:

- create, destroy, load, save, activate, or unload scenes/worlds;
- enumerate entities or components itself;
- own entity IDs, World IDs, Scene IDs, or scene metadata;
- subscribe to Level 3 events or introduce hidden polling;
- add a second metrics registry or a scene-specific diagnostics singleton;
- create metric names with unbounded per-entity or per-world cardinality;
- log the metric update through the same diagnostics pipeline as a substitute for publishing it;
- throw away or reinterpret the caller's count as an increment;
- block a world mutation or frame-critical path on diagnostics I/O;
- make scene correctness depend on diagnostics availability.

## 7. Failure behavior and isolation

Diagnostics is an observability side path. A failure to publish `scene.entities` MUST NOT invalidate a successful scene operation, corrupt a World, prevent an entity mutation, or stop a runtime session.

The current public function returns `void`, so it does not expose a structured publication result to its caller. This is a limitation of the present API contract and must not be disguised as a guarantee that metric publication can never fail. Registry access may require allocation and can encounter resource failures.

Until the public interface is evolved to return a diagnostic result or otherwise expose publication status, callers must invoke the adapter outside critical state transitions and apply an explicit exception-isolation policy appropriate to their boundary. A caller must never translate a diagnostics publication failure into a scene-operation failure.

If the API is later changed to return `DiagnosticResult<void>` or another explicit status, the declaration, implementation, consumers, tests, export surface, and documentation must be updated together. Do not silently change the signature or invent a second overload with ambiguous semantics.

No failure path may recursively report its own failure through the same metric update path. A fallback diagnostic mechanism, if required, must be independent, bounded, and safe for the context in which it is used.

## 8. Lifecycle and stale-value handling

The adapter does not own a scene lifecycle and must not infer one. The owning integration point is responsible for publishing samples at lifecycle boundaries.

The reporting owner should define and test the following cases:

- initial scene activation;
- successful scene load or replacement;
- entity creation and destruction;
- bulk structural changes;
- scene unload or deactivation;
- transition between reporting scopes;
- shutdown of the owning runtime/session;
- diagnostics service initialization and shutdown ordering.

For the single-scope gauge contract, a scene replacement must result in a new sample from the new active scope. Unloading the reporting scope must not leave a stale value presented as the population of a live scene. If the product needs historical scene populations, those belong in a separately defined time-series or event model; this gauge represents the current sample only.

The adapter must not cache the last count independently. The registry's gauge is the published observation; Level 3 remains the source of truth.

## 9. Privacy and security

Entity population is an aggregate measurement and should not require entity names, object contents, asset paths, user content, or identifiers.

The adapter must accept only the scalar count and must not expand its interface to include sensitive scene payloads. It must not log entity names, component values, serialized scene contents, local paths, or project data.

If scoped metrics are introduced later, identifiers must be reviewed for privacy, stability, and cardinality. User-controlled names or arbitrary asset identifiers must not become metric labels.

## 10. Build, packaging, and public-header integration

The owning build file is:

`Levels/Level_1_Foundation/LoggingDiagnostics/CMakeLists.txt`

The translation unit belongs to the existing `GPlatformDiagnostics` library target. It must remain part of that target so consumers receive one canonical diagnostics implementation.

The public declaration is supplied through the existing diagnostics include root. The umbrella header is:

`include/GPlatform/Diagnostics/Diagnostics.hpp`

The adapter implementation must compile under the repository's C++20 target and existing warning policy. It must not introduce a Level 3 include path or link dependency into Level 1.

Any public API change must preserve the exported target and installed-header contract. Build registration, public declarations, installation rules, and consumer tests must remain synchronized.

## 11. Testing strategy

The adapter needs tests that prove its behavior, not merely that the translation unit compiles.

### 11.1 Level 1 adapter contract tests

Tests owned by LoggingDiagnostics should verify:

- the public declaration is available through the supported diagnostics include;
- calling `RecordSceneEntities(n)` publishes the expected `scene.entities` gauge value;
- a second call replaces the prior value rather than adding to it;
- zero is represented as a valid empty population;
- values that decrease are accepted;
- the metric is visible through the canonical registry snapshot;
- repeated calls do not create duplicate metric identities;
- concurrent publication is memory-safe, with ordering expectations stated separately;
- diagnostics publication failures cannot corrupt the logger, registry, or unrelated metric values.

Tests should isolate global singleton state where possible. If the singleton cannot be reset safely, tests must use a unique process or an explicitly supported test seam rather than relying on order-dependent global state.

### 11.2 Level 3 integration tests

Cross-level integration tests should remain owned and labelled according to the repository's test-ownership rules. They should prove that the Level 3 owner samples the authoritative `World::EntityCount()` and publishes the intended scope at the appropriate lifecycle boundaries.

Scenarios should include:

- an empty World;
- entity creation and deletion;
- a bulk load that changes the population;
- scene replacement;
- unload/deactivation and stale-gauge prevention;
- multiple simultaneous worlds, proving the chosen single-scope policy or the semantics of a future scoped API;
- concurrent mutation, proving that sampling occurs through a valid synchronization boundary.

The test must not assume that the adapter itself owns or can safely inspect the World.

### 11.3 Build and consumer verification

The acceptance suite should also verify:

- the source is compiled exactly once into `GPlatformDiagnostics`;
- no duplicate implementation or duplicate public declaration exists;
- an external consumer can include `GPlatform/Diagnostics/Diagnostics.hpp` and link the exported diagnostics target;
- installed headers expose the integration declaration;
- supported platform configurations compile with the repository's warning policy.

A test file existing is not evidence that it was executed or passed. Test results must identify the actual command, toolchain, environment, and exit status.

## 12. Performance requirements

The adapter must be cheap relative to scene operations, but it is not a real-time primitive.

- No entity iteration or component traversal is permitted inside the adapter.
- No file, console, or network I/O is permitted.
- No thread creation, waiting, polling, or retry loop is permitted.
- No unbounded queue or cache is permitted.
- Metric lookup should be amortized or sampled at an appropriate boundary if profiling proves repeated lookup is material; any cache must respect registry and service lifetime and must not create a competing registry.
- The caller should avoid publishing unchanged values at an unnecessarily high frequency when the sampling policy permits change-driven updates.
- Performance claims require measurements on declared hardware and builds.

The adapter must never be placed on a hard-real-time audio callback or another path whose contract forbids locks or allocations.

## 13. Observability semantics and interpretation

Consumers of `scene.entities` should interpret the value as:

| Property | Contract |
|---|---|
| Metric name | `scene.entities` |
| Metric kind | Gauge |
| Unit | entities (count) |
| Value | Absolute population sample |
| Update behavior | Replace previous sample |
| Valid direction | May increase or decrease |
| Identity scope | One explicitly designated reporting scope under the current API |
| Source of truth | Level 3 World/Scene owner |
| Ownership of metric | Level 1 LoggingDiagnostics |
| Historical meaning | Not a durable event history |
| Per-entity detail | Not provided |

Dashboards and alerts must not treat this gauge as a creation rate, destruction rate, total lifetime entity count, or guaranteed sum across all loaded worlds.

## 14. Current repository observations (not normative guarantees)

The following observations describe the inspected `main` snapshot and are included to make the boundary auditable. They do not weaken the normative contract above.

- `SceneDiagnosticsAdapter.cpp` currently defines `RecordSceneEntities(std::uint64_t)` in `GPlatform::Diagnostics::Integrations`.
- The current implementation obtains `DiagnosticsService::Instance().Metrics()`, requests `GetGauge("scene.entities")`, and calls `Set(static_cast<double>(count))`.
- `Integrations.hpp` declares the function, and `Diagnostics.hpp` includes that integration header.
- `LoggingDiagnostics/CMakeLists.txt` includes this translation unit in `GPlatformDiagnostics`.
- The Level 3 `World` public interface exposes `EntityCount()` and `GetWorldId()`. The adapter currently accepts only a count and therefore does not preserve World identity.
- The inspected LoggingDiagnostics test target list does not contain a dedicated SceneDiagnosticsAdapter test target. The presence of other diagnostics tests does not prove this adapter's contract is covered.
- The current `void` signature has no explicit error result, and the current metric representation stores values as `double`.

These are repository observations, not claims that all proposed tests, lifecycle hooks, multi-world semantics, or failure guarantees already exist. This README specifies the desired contract and the evidence needed to establish it.

## 15. Acceptance criteria

The translation unit is acceptable when all of the following are true:

1. It remains the single Level 1 implementation of the scene entity metric integration.
2. The public declaration and implementation agree exactly and are exposed through the supported diagnostics headers.
3. The metric is a Gauge named `scene.entities` and represents an absolute entity count.
4. The source of the count remains the authoritative Level 3 World/Scene owner.
5. The adapter has no dependency on Level 3 implementation headers or scene lifecycle ownership.
6. The reporting scope is unambiguous; concurrent worlds cannot silently masquerade as one aggregate or independent series.
7. The caller samples consistently and does not invoke the adapter while holding unsafe world locks or from hard-real-time paths.
8. Diagnostics failure cannot change the result of a scene operation.
9. No scene payload, entity identity, user content, or sensitive project data is collected.
10. The metric's floating-point representation limits are documented and not overstated.
11. Unit and cross-level integration tests cover value semantics, lifecycle, scope, and concurrency.
12. The source is built once into the canonical `GPlatformDiagnostics` target and the public contract is available to installed consumers.
13. Build/test claims are backed by actual execution evidence; unexecuted tests remain explicitly marked Not run.

## 16. Non-goals

This file is not responsible for:

- defining the World or Scene model;
- counting entities by traversing the scene;
- tracking entity creation/destruction events individually;
- maintaining per-world history or analytics;
- owning scene IDs or lifecycle;
- publishing renderer, memory, frame-time, event-bus, project, or plugin metrics;
- implementing the diagnostics service, metric registry, exporters, sinks, or dashboards;
- providing a replacement for Level 3 scene diagnostics or Level 6 runtime observability.

**Design principle:** Level 3 owns the truth about scenes and entities. Level 1 receives a completed aggregate observation and publishes it through the one canonical diagnostics metric system. The adapter must remain a small, one-way, failure-isolated boundary between those responsibilities.
