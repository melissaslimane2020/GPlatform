# EventBusFacadeCompatibilityTests.cpp — Normative Engineering Specification

> **Document type:** Target-state specification for the test source beside this file.  
> **Owner:** Level 1 Foundation / EventBus.  
> **Canonical test source:** `Levels/Level_1_Foundation/EventBus/tests/EventBusFacadeCompatibilityTests.cpp`  
> **Build owner:** `Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt`  
> **Production API owner:** `Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/`  
> **Compatibility API:** `Levels/Level_1_Foundation/EventBus/include/GPlatform/Core/EventBus.hpp`  
> **CTest identity:** `GPlatform.Events.EventBusFacadeCompatibilityTests`

This document specifies what the test **must guarantee when fully implemented**. It is not a claim that the current source already covers every requirement, nor that any build or test has passed.

---

## 1. Mission

`EventBusFacadeCompatibilityTests.cpp` is the executable compatibility gate for the public EventBus facade. Its purpose is to detect accidental breaking changes in the stable public entry points used by GPlatform systems and by existing consumers.

The test protects the boundary between:

- the public type `GPlatform::Events::EventBus`;
- the compatibility type `GPlatform::Core::EventBus`;
- the public configuration, result, lifecycle, snapshot, and subscription types;
- the implementation hidden behind `GPlatform::Events::Detail::EventBusCore`.

The test must prove that consumers can include the supported public headers, construct and use the facade through documented signatures, receive stable result semantics, manage subscription lifetime safely, and observe a well-defined shutdown state.

It is deliberately a **facade compatibility test**, not a second copy of the EventBus functional, concurrency, persistence, security, routing, or distributed integration suites.

## 2. Architectural ownership and dependency direction

### 2.1 Single implementation owner

The implementation and mutable runtime state remain owned by Level 1 EventBus. The public facade must remain a thin, stable API boundary. Internal implementation classes under `GPlatform::Events::Detail` are not consumer-facing extension points.

The compatibility alias in `GPlatform/Core/EventBus.hpp` must continue to refer to the canonical `GPlatform::Events::EventBus` type. It must not introduce a second class, wrapper with divergent behavior, separate storage, or independent lifecycle.

### 2.2 Permitted test dependencies

The test may depend on:

- `GPlatform::Events` as the production library target;
- public headers installed/exported by EventBus;
- the C++ standard library;
- CTest registration owned by the EventBus test directory.

It must not:

- include private implementation headers such as `detail/EventBusCore.hpp`;
- instantiate internal registries, dispatch engines, or lifecycle coordinators;
- compile production implementation files directly into the test executable;
- link against private object files or duplicate production dependencies;
- depend on repository-root include directories or unrelated Level 1 internals;
- use test-only hooks that alter production behavior.

The test should validate the same public surface available to a downstream consumer.

## 3. Public headers and API surface under protection

The test should compile through the public include paths, using the canonical facade header and the compatibility header:

- `<GPlatform/Events/EventBus.hpp>`
- `<GPlatform/Core/EventBus.hpp>`

Where a scenario needs public supporting declarations, use their public owning headers, for example:

- `<GPlatform/Events/EventBusConfig.hpp>`
- `<GPlatform/Events/EventResult.hpp>`
- `<GPlatform/Events/EventSubscription.hpp>`
- `<GPlatform/Events/EventSubscriptionOptions.hpp>`
- `<GPlatform/Events/EventBusTypes.hpp>`

Do not make this test depend on a broad umbrella include merely to hide missing direct includes. Each public header that is relied upon should be included explicitly. The umbrella `Events.hpp` may receive a separate compile smoke test if umbrella-header integrity is an explicit requirement, but that must not replace direct facade-header coverage.

The following API elements are part of the compatibility surface and should be checked wherever they are declared public:

| Surface | Required compatibility property |
|---|---|
| `GPlatform::Events::EventBus` | Canonical concrete facade type |
| `GPlatform::Core::EventBus` | Exact compatibility alias to the canonical facade |
| `EventBusConfig` | Accepted by the supported constructor |
| `Subscribe<T>(callable, options)` | Public typed subscription entry point |
| `Publish<T>(event, context, principal)` | Public synchronous publication entry point |
| `EventSubscription` | Move-only RAII subscription handle |
| `EventResult` | Stable result object with status and delivery count |
| `EventStatus` | Public result-status vocabulary |
| `EventBusSnapshot` / `Snapshot()` | Public observable lifecycle snapshot |
| `Shutdown(bool)` | Public orderly shutdown entry point |

The test must not freeze private member layout, implementation inheritance, internal synchronization primitives, or incidental diagnostic strings.

## 4. Compile-time compatibility contract

Compile-time assertions are essential because runtime tests cannot detect every source-level API break.

### 4.1 Canonical type identity

The compatibility header must expose the exact canonical type:

```cpp
static_assert(std::is_same_v<
    GPlatform::Core::EventBus,
    GPlatform::Events::EventBus>);
```

A separately implemented legacy class is not acceptable. Type identity ensures that both namespaces share the same constructor behavior, state, overload set, ownership rules, and ABI-level class identity to the extent guaranteed by the library's build contract.

### 4.2 Construction

The public facade must remain constructible with the default configuration and with an explicit `EventBusConfig`:

```cpp
static_assert(std::is_default_constructible_v<GPlatform::Events::EventBus>);
static_assert(std::is_constructible_v<
    GPlatform::Events::EventBus,
    GPlatform::Events::EventBusConfig>);
```

If the project intentionally changes constructor policy in a future major API version, that change must be accompanied by an explicit compatibility/versioning decision and updated consumer migration documentation. The test must not silently adapt to an accidental constructor removal.

### 4.3 Ownership semantics

The EventBus object owns worker and lifecycle state and must not be accidentally copied:

```cpp
static_assert(!std::is_copy_constructible_v<GPlatform::Events::EventBus>);
static_assert(!std::is_copy_assignable_v<GPlatform::Events::EventBus>);
```

Do not assert move support unless it is deliberately added to the public contract and its ownership semantics are specified. The absence of copyability is a safety property, not an implementation inconvenience.

### 4.4 Subscription handle semantics

The public subscription handle is an owning RAII token. Its move-only contract should be protected:

```cpp
static_assert(!std::is_copy_constructible_v<EventSubscription>);
static_assert(!std::is_copy_assignable_v<EventSubscription>);
static_assert(std::is_move_constructible_v<EventSubscription>);
static_assert(std::is_move_assignable_v<EventSubscription>);
```

These assertions prevent accidental duplication of cancellation authority and protect the intended transfer-of-ownership behavior.

### 4.5 Signature-level smoke checks

Where overload stability is important, use small compile-only expressions or carefully typed member/function expressions to prove that documented calls remain well-formed. Avoid brittle assertions against private implementation signatures or every overload inherited from internal types.

At minimum, compilation must exercise:

- default construction;
- explicit configuration construction;
- typed subscription with a callable;
- synchronous publication of a matching event type;
- snapshot retrieval;
- explicit subscription reset;
- shutdown.

## 5. Runtime contract

The runtime section should remain short, deterministic, and focused on the public facade.

### 5.1 Minimal event fixture

Define a local test event with a simple value field. It must be:

- independent of application systems;
- deterministic and cheap to copy;
- free of external resources;
- free of global mutable state;
- uniquely named within the test translation unit.

The event should carry a recognizable value so the test can prove that the subscriber receives the correct payload rather than merely observing that a callback happened.

### 5.2 Construct and start

Construct the facade using the public API. If an explicit configuration is used, keep it valid and minimal. Avoid depending on default worker-count timing or machine load for correctness.

Construction must complete successfully for a valid configuration. Invalid configuration behavior belongs primarily to focused configuration/core tests; it should only be included here if required to preserve a documented constructor compatibility guarantee.

### 5.3 Subscribe and publish

Register one typed subscriber through the public `Subscribe<T>` API. The callback must observe the expected event value.

Publish one event synchronously through the public `Publish()` API and verify all of the following:

1. the result status is the documented synchronous-delivery status (`EventStatus::Delivered`) for this successful one-subscriber scenario;
2. the delivered count is exactly one;
3. the callback was invoked exactly once;
4. the callback observed the exact payload value that was published.

The test must distinguish a successful delivery from mere queue acceptance. It must not treat `Accepted` or `AcceptedQueued` as interchangeable with `Delivered` for this synchronous scenario.

### 5.4 Subscription cancellation

Explicitly reset the returned subscription handle. The test must verify that the handle reports inactive after reset, where that query is part of the public handle contract.

A focused follow-up publication may verify that the cancelled callback is not invoked again. The callback counter must be checked before and after the publication. The expected result for a publication with no remaining matching subscribers must follow the documented `NoSubscribers` semantics, not an invented success code.

The test must not rely on destruction order alone to prove explicit cancellation. RAII destruction is a separate safety net and should be covered by a small scope-based case if it adds distinct value.

### 5.5 Shutdown and snapshot

Call the public shutdown operation and inspect the public snapshot. The final state must be `EventBusState::Stopped`.

The test must not infer successful shutdown solely from the absence of a crash. It must explicitly observe the state transition exposed by the public API.

If the public API later distinguishes timeout, reentrant shutdown, or invalid timeout statuses, those richer cases belong in the focused lifecycle suite unless they are necessary to preserve a facade signature.

### 5.6 Idempotent cleanup

The test should be safe if cleanup is reached after an earlier assertion failure or exception. Use a small scope/guard pattern only if it can be implemented without obscuring the behavior under test. Do not let cleanup introduce nondeterministic waits or mask the original failure.

## 6. Compatibility behavior that must not be duplicated here

The following behaviors are important to EventBus but have dedicated test ownership elsewhere. This test should not become a catch-all:

| Concern | Primary test owner |
|---|---|
| Detailed publish/subscribe, schema validation, and event dispatch | `EventCoreTests` |
| Subscription cancellation races, pause/resume, and wait-for-idle | `EventSubscriptionLifecycleTests` |
| Multi-threaded publishers and shutdown races | `EventConcurrencyTests` |
| Queue capacity, overflow, and backpressure | `EventQueueTests` |
| Routing policy and authorization decisions | Routing/security contract tests |
| Middleware ordering and failure propagation | `EventMiddlewarePipelineTests` |
| Retry and dead-letter behavior | Retry/recovery tests |
| Journal, audit, checkpoint, and outbox persistence | Persistence/durability tests |
| Binary codec robustness and fuzzing | Binary property/fuzz tests |
| TCP, process integration, peer security, and distributed delivery | Distributed EventBus tests |

A small smoke assertion may touch a neighboring public type when needed to prove facade usability, but it must not reimplement another test suite's behavioral matrix.

## 7. Compatibility matrix

The test should maintain a concise matrix of supported consumer forms. Every row represents a compile-time and/or runtime guarantee that must be intentional.

| Consumer form | Expected contract |
|---|---|
| Include `GPlatform/Events/EventBus.hpp` | Canonical facade is available |
| Include `GPlatform/Core/EventBus.hpp` | Legacy namespace remains available |
| Use `GPlatform::Events::EventBus` | Canonical type constructs and operates |
| Use `GPlatform::Core::EventBus` | Same exact type and behavior |
| Construct with no arguments | Valid default configuration path |
| Construct with `EventBusConfig` | Explicit configuration path remains source-compatible |
| Subscribe with a typed callable | Callback receives the documented const event reference |
| Publish synchronously | Result distinguishes delivery from acceptance |
| Retain/move/reset subscription | Ownership and cancellation remain explicit |
| Query `Snapshot()` | Public lifecycle state remains observable |
| Call `Shutdown()` | Public lifecycle reaches the stopped state |

If a compatibility row is intentionally removed, the change must be treated as an API migration, not as a test cleanup.

## 8. Determinism and test-quality requirements

The test must be reliable on supported CI and developer machines:

- No arbitrary sleeps.
- No dependence on wall-clock timing for a simple synchronous publish.
- No network, filesystem, database, environment-variable, or external service dependency.
- No random inputs unless seeded and reported.
- No shared global test state.
- No detached threads.
- No unbounded loops or unbounded waits.
- No callback that captures references whose lifetime ends before delivery is complete.
- No reliance on callback execution after the subscription handle has been destroyed.
- No swallowed test failures.
- No assertions whose expressions have required side effects.
- No testing of implementation-specific callback scheduling order unless that order is a documented API guarantee.

For the synchronous facade path, use ordinary local state where the API guarantees the callback completes before `Publish()` returns. If a future supported mode makes that path asynchronous, the test must use explicit synchronization rather than a sleep.

## 9. CMake and CTest contract

The executable is owned by:

`Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt`

The owning CMake file must:

1. Declare the stable target name `EventBusFacadeCompatibilityTests`.
2. Compile the test as C++20.
3. Link only through `GPlatform::Events` for production EventBus functionality.
4. Keep test-only warning and assertion settings local to the test target.
5. Keep assertions active in all configurations used to validate the test.
6. Apply the selected EventBus sanitizer policy through the existing module helper.
7. Register the executable as `GPlatform.Events.EventBusFacadeCompatibilityTests`.
8. Register it only when `GPLATFORM_EVENTS_BUILD_TESTS` is enabled.
9. Avoid registering a CTest entry when the executable is not built.
10. Avoid changing global compiler flags, global CRT policy, or production library instrumentation merely for this test.

The EventBus module already owns independent test, stress, fuzzer, benchmark, and sanitizer switches. This facade test belongs to the normal test suite. It must not be moved into the stress or fuzz profile because its purpose is fast API compatibility feedback.

The test source must not add its own `main()` contract beyond the one executable entry point, and must not be compiled into the production EventBus library.

## 10. Assertions and failure diagnostics

Every failed condition should identify the violated compatibility promise.

Prefer clear helper names or small assertion messages for the following categories:

- public type identity;
- constructor availability;
- copy prohibition;
- subscription ownership;
- successful synchronous delivery;
- exact delivered count;
- payload preservation;
- cancellation state;
- no callback after cancellation;
- stopped lifecycle state.

The current CMake setup deliberately undefines `NDEBUG` for test targets. Preserve that guarantee. Do not replace runtime assertions with debug-only behavior in production code.

If the test adopts a dedicated assertion helper, it must always evaluate the checked expression and produce a non-zero process exit on failure in every build configuration. Do not introduce a new test framework dependency for this small executable without a repository-wide decision.

## 11. API evolution and versioning rules

The EventBus implementation is allowed to evolve internally while the public facade remains stable. The compatibility test must therefore be written against public declarations and observable behavior, not internal structure.

Changes that require deliberate compatibility review include:

- renaming or removing either public facade namespace;
- changing the `GPlatform::Core::EventBus` alias target;
- removing or changing the default/configuration constructor;
- making EventBus copyable;
- changing the public typed subscription call shape;
- changing synchronous `Publish()` result semantics;
- changing the ownership or move-only semantics of `EventSubscription`;
- removing or changing the public snapshot/shutdown contract;
- moving public headers or changing their installed include paths.

A breaking change must be accompanied by an intentional major-version or migration policy decision. The test must not be weakened merely to make an unreviewed API break pass.

## 12. Non-goals

This file is not responsible for:

- validating every EventBus feature;
- proving distributed exactly-once delivery;
- measuring throughput or latency;
- testing internal lock-free behavior;
- validating storage corruption recovery;
- testing network encryption or authentication;
- checking all EventBus configuration validation branches;
- asserting private class layout or implementation inheritance;
- benchmarking callback dispatch;
- testing the entire Level 1 Foundation composition.

Those responsibilities remain with the focused tests and system-level suites.

## 13. Acceptance criteria

The test is ready for production use when all of the following are true:

- [ ] Both public facade headers compile in a consumer translation unit.
- [ ] The compatibility alias is exactly the canonical EventBus type.
- [ ] The default and explicit-configuration constructors remain available.
- [ ] EventBus remains non-copyable.
- [ ] EventSubscription remains move-only.
- [ ] A typed subscriber can be registered through the facade.
- [ ] Synchronous publication returns the documented delivered status.
- [ ] The delivered count is exact for the controlled scenario.
- [ ] The subscriber observes the exact published payload.
- [ ] Explicit reset deactivates the subscription.
- [ ] A cancelled subscriber is not invoked by a later publication.
- [ ] Snapshot reports the stopped state after shutdown.
- [ ] No internal implementation header is included.
- [ ] The target links to `GPlatform::Events`, not duplicated implementation sources.
- [ ] CTest discovers the stable namespaced test identity.
- [ ] Assertions remain active in supported test configurations.
- [ ] The test is deterministic, bounded, offline, and free of arbitrary sleeps.
- [ ] The test remains focused on facade compatibility and does not duplicate neighboring suites.

## 14. Local verification procedure

Run these commands from a configured build directory after configuring the repository with the EventBus normal test option enabled:

```powershell
cmake --build . --config Debug --target EventBusFacadeCompatibilityTests
ctest --output-on-failure -R "^GPlatform\\.Events\\.EventBusFacadeCompatibilityTests$"
```

For a clean configuration, use the repository's documented generator and toolchain, with `GPLATFORM_EVENTS_BUILD_TESTS=ON` or the repository-level test option that enables it. Do not assume that a successful compile alone proves CTest registration; verify the named test is discoverable and actually executes.

Useful broader checks, when intentionally requested, include the full EventBus test suite and the separate concurrency/sanitizer profiles. They are not prerequisites for changing the source file's public API contract, and they must be reported separately from this focused compatibility test.

## 15. Final engineering rule

This test must stay small enough to answer one precise question:

**Can a downstream GPlatform consumer continue to use the canonical EventBus facade and its supported compatibility namespace without source-level surprises or observable contract regressions?**

If it proves that question through public headers, compile-time guarantees, one deterministic end-to-end facade interaction, explicit subscription cancellation, and observable shutdown, it is doing its job. If it grows into a second implementation test suite or reaches into private internals, it has crossed its ownership boundary.
