# EventCoreTests.cpp — Core EventBus Contract and Verification Specification

**Document status:** Normative target-state specification  
**Owning level:** Level 1 — Foundation  
**Owning system:** EventBus  
**Test source:** \`tests/EventCoreTests.cpp\`  
**Specification:** \`tests/EventCoreTests.cpp.README.md\`  
**Public dependency:** \`GPlatform::Events\`  
**Public include:** \`<GPlatform/Events/Events.hpp>\` or the narrow public headers needed by an individual test  
**Language:** C++20  
**CTest identity:** \`GPlatform.Events.EventCoreTests\`  
**Build owner:** \`Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt\`

This document defines what EventCoreTests.cpp is required to prove. It is a behavioral contract and a verification plan, not an inventory of current implementation limitations and not a claim that every listed test has already been implemented or passed.

---

## 1. Mission

EventCoreTests.cpp is the fast, deterministic, public-contract test for the essential local EventBus experience:

1. Construct a valid EventBus with an explicit configuration.
2. Register and validate stable event schemas.
3. Register and retire subscriptions through the public RAII API.
4. Publish typed events synchronously and verify the observable delivery result.
5. Verify priority and one-shot subscription semantics.
6. Exercise the basic asynchronous acceptance/completion contract without duplicating the dedicated concurrency suite.
7. Verify that listener exceptions become explicit delivery failures rather than escaping across the EventBus boundary.
8. Verify the public lifecycle and snapshot contract at a basic integration level.
9. Shut down cleanly and prove that the stopped state is externally observable.

The test must answer one central question:

**Does the public EventBus core preserve its documented event, schema, subscription, delivery-result, and lifecycle contracts in ordinary local use?**

The test is not a substitute for the focused queue, routing, middleware, subscription-lifecycle, concurrency, persistence, security, or distributed transport suites. It may use those public features in a small end-to-end smoke scenario, but it must not become the second owner of their exhaustive test matrix.

## 2. Architectural ownership and boundaries

EventBus is owned by Level 1 Foundation. EventCoreTests.cpp is owned by EventBus and verifies its public contract. It must not implement a parallel dispatcher, inspect private implementation state, or link private production source files directly.

| Concern | Authoritative owner | EventCoreTests.cpp responsibility |
|---|---|---|
| EventBus construction and lifecycle | EventBus core | Verify valid construction, observable state, snapshot, and clean shutdown |
| Event schema identity and validation | EventSchema / EventSchemaRegistry | Verify explicit schema registration, rejection of invalid payloads, and rejection of unregistered wire identities |
| Subscription registration and public handle | EventSubscription / EventBus public API | Verify ordinary subscribe, delivery, priority, once behavior, and basic RAII use |
| Synchronous publication result | EventBus public API | Verify status, delivered count, and callback effects agree |
| Asynchronous dispatch internals | Async queue and delivery executor | Verify one representative accepted-to-completed flow only |
| Queue capacity and overflow policy | EventQueue | Do not duplicate exhaustive capacity, overflow, timeout, and backpressure tests |
| Consumer quotas and selected-slot snapshots | Async consumer admission and subscription registry | Leave adversarial and race-heavy cases to EventConcurrencyTests |
| Subscription move/reset races | Subscription lifecycle | Leave exhaustive lifecycle and in-flight retirement cases to EventSubscriptionLifecycleTests |
| Routing policy and authorization | EventRouter and access controller | Do not duplicate policy matrices owned by EventRoutingContractTests and EventSecurityTests |
| Middleware ordering and capability enforcement | EventMiddlewarePipeline | Do not duplicate middleware-specific cases |
| Retry scheduling and retry policy | EventRetryPolicy / EventRetryScheduler | Do not test retry timing or scheduler internals here |
| Dead-letter storage | DeadLetterQueue / EventDeadLetterStore | Do not test dead-letter persistence or retention here |
| Binary protocol framing | Distributed protocol | Do not test frame encoding/decoding here |
| Durable journal, outbox, checkpoint and recovery | Their respective EventBus stores and tests | Do not test persistence guarantees here |
| Metrics semantics | EventMetrics | Use a basic snapshot only; leave metric semantics to EventMetricsTests |

The public API is the test boundary. The test should consume the same exported target as a real GPlatform subsystem or external consumer.

## 3. Public contract under verification

### 3.1 Construction and configuration

The test must construct EventBus through its public constructor and a deliberately chosen EventBusConfig. Configuration values must be explicit whenever they affect the expected behavior.

The fixture must verify the configuration contract at the public boundary:

- A valid queue policy, positive queue capacity, positive worker count, non-negative enqueue timeout, and positive history capacity permit construction.
- Schema validation is enabled or disabled explicitly according to the scenario. The default must never be relied on accidentally when the test is proving validation behavior.
- An invalid configuration is rejected through the documented failure mechanism. The test must not accept a partially initialized bus as valid.
- Authentication requirements and access-controller dependencies must be configured consistently. A test that is not about authentication must not accidentally enter an authenticated mode.
- Local unregistered events are allowed only through an explicit local opt-in when that is the behavior under test. The test must never imply that local opt-in makes an event suitable for durable or distributed use.

A fixture must make the policy visible at its construction site. Hidden global configuration and order-dependent setup are prohibited.

### 3.2 Event schema identity

Every event used to verify schema registration must have an explicit EventSchema specialization with:

- A stable, non-empty schema name.
- A stable, non-empty owner.
- A non-zero schema version.
- A valid descriptor whose limits and classification are internally consistent.
- A payload validator that returns true for valid input and false for invalid input.
- A useful diagnostic string for invalid input.

The schema identity must not depend on compiler-specific type names, RTTI spellings, source file names, memory addresses, or process-local registration order.

The test must prove at least these outcomes:

1. Registering a valid explicit schema succeeds.
2. Registering the same identity again follows the registry's documented duplicate-registration behavior.
3. An event whose validator rejects its payload returns ValidationFailed.
4. A validation failure does not invoke subscribers.
5. A type with no explicit stable schema identity is not silently accepted as a durable or wire-identified event.
6. Local unregistered delivery, if exercised, requires an explicit local-only opt-in and must not weaken distributed schema requirements.

Schema-registry compatibility matrices, persistence, migrations, descriptor size limits, and hostile metadata cases belong to the dedicated schema and routing/security suites.

### 3.3 Synchronous publish and subscribe

A minimal core scenario must establish the complete synchronous path:

- Create a bus.
- Register the event contract or explicitly opt into the local-only test event.
- Subscribe a callback.
- Publish one immutable value event.
- Capture the EventResult.
- Verify the result status and delivered count.
- Verify the callback observed the expected payload exactly once.
- Retire the subscription and prove a subsequent publication no longer invokes it.

The callback must observe the payload value that was published. The test must not rely on a mutable publisher-side object being modified after publication.

For every publication, the result and observed callback count must agree. A status that claims successful delivery while the callback did not run is a failure. A callback that runs more than once for one ordinary single publication is a failure unless a separately documented delivery mode explicitly permits it.

The test must distinguish these outcomes rather than treating every truthy EventResult as equivalent:

- Delivered: synchronous delivery completed.
- NoSubscribers: publication followed the documented no-subscriber path.
- Rejected: the event was not admitted under the active contract or policy.
- ValidationFailed: schema or payload validation rejected the event.
- ListenerFailed: a listener failed and the failure was surfaced through the documented result.
- Stopped: the bus no longer accepts work.
- Other statuses: assert them only in the scenario that deliberately causes them.

The test must not infer delivery solely from EventResult::Accepted() or its boolean conversion. It must assert the exact status and the independently observed callback effects.

### 3.4 Subscription priority

The core test must prove the public ordering rule for subscriptions of the same event type:

- Higher priority callbacks execute before lower priority callbacks.
- Equal-priority callbacks preserve the documented deterministic tie-breaking rule, normally registration order if that is the public contract.
- The delivered count reflects callbacks actually invoked.
- The test must not use thread scheduling or timing to infer callback order.

Use a small ordered vector or equivalent observer. Assert the complete expected sequence, not only the first or last callback.

The dedicated subscription lifecycle suite may also test priority, but EventCoreTests should retain one concise baseline assertion because priority is part of the ordinary public subscription contract.

### 3.5 One-shot subscriptions

A subscription configured as one-shot must be invoked no more than once according to the documented consumption point.

The test must:

- Publish enough matching events to prove the one-shot callback is not invoked twice.
- Verify a persistent subscription continues to receive the same publications.
- Verify delivered counts for each publication.
- Avoid depending on callback registration order where that is not part of the one-shot contract.
- Prove that the one-shot subscription is no longer eligible after it has been consumed.

The test must not use a sleep to wait for a synchronous one-shot callback. The publication return is the synchronization point for synchronous delivery.

### 3.6 Basic asynchronous acceptance and completion

EventCoreTests may include one compact asynchronous smoke test to protect the public distinction between queue admission and completed delivery.

It must prove:

1. PublishAsync returns AcceptedQueued when the event has been admitted to the asynchronous path.
2. The callback executes on the asynchronous path and observes the expected event.
3. The completion callback receives one terminal EventResult.
4. The completion result reports the expected terminal status and delivered count.
5. The test waits for completion with a finite deadline.
6. The test does not treat AcceptedQueued as proof that delivery has already completed.

The completion callback must be safe to execute on an EventBus worker thread. It must not throw, block indefinitely, call a destructive shutdown path, or mutate shared test state without synchronization.

A promise/future or condition variable may be used as a synchronization primitive. Each completion channel must be fulfilled exactly once. The test must report a clear failure if the deadline expires.

This file must not reproduce the full asynchronous queue matrix. The following belong to EventConcurrencyTests.cpp and the queue/consumer-specific tests:

- Concurrent producer races.
- Per-consumer maxInFlight and maxPendingDeliveries boundaries.
- ConsumerOverloaded behavior under blocked callbacks.
- Independent consumer progress under overload.
- Queue overflow, RejectNewest, DropOldest, and BlockProducer behavior.
- Enqueue timeout and queue saturation.
- Subscriber-set snapshots across queue delay.
- Cancellation and replacement while a worker is blocked.
- Repeated race amplification and stress loops.
- Shutdown racing with admitted work.

### 3.7 Listener failure isolation

A listener that throws must not allow an exception to escape unexpectedly through the EventBus public boundary or terminate an asynchronous worker.

The core smoke test must verify the documented failure status, such as ListenerFailed, for the affected publication. It must verify that the failure is observable through the returned or completion EventResult.

Where the public contract promises isolation between subscribers, a small scenario may verify that another eligible subscriber still receives the event. The test must assert exact callback counts and must not mistake partial delivery for total success.

The test must not assert implementation-specific exception text unless the message is explicitly part of the stable public API. Error categories and status codes are the primary contract.

### 3.8 Lifecycle and snapshot

The test must exercise the public lifecycle only:

- A newly created bus reports the documented initial state.
- A running bus reports a running state when that state is exposed by the public contract.
- Snapshot values are internally plausible and are read through the public Snapshot API.
- Shutdown completes within a finite deadline under an idle or deliberately controlled fixture.
- After shutdown, the public snapshot reports Stopped.
- New work after stop follows the documented rejection status.
- Shutdown is safe to call according to the documented idempotency contract.

Do not inspect worker objects, private queue nodes, internal mutexes, or implementation-only counters. Detailed shutdown races, reentrant shutdown, timeout handling, and in-flight callback retirement belong to EventConcurrencyTests and EventSubscriptionLifecycleTests.

## 4. Required test organization

The source must remain readable as a sequence of independent contract scenarios. Each scenario should have:

1. A descriptive fixture or test function name.
2. Explicit setup.
3. One behavior under examination.
4. One or more exact observable assertions.
5. Cleanup that executes even if an assertion or callback fails.

A preferred logical organization is:

| Scenario | Minimum proof |
|---|---|
| Configuration validity | Valid configuration is accepted; invalid configuration is rejected |
| Explicit schema registration | Stable descriptor registers successfully |
| Schema validation failure | Invalid payload is rejected and no listener is called |
| Local publish/subscribe | One publication reaches the expected subscriber exactly once |
| No-subscriber result | Result is NoSubscribers and callback count remains zero |
| Priority ordering | Callback order equals the documented priority order |
| One-shot behavior | One-shot callback runs once; persistent callback remains active |
| Async smoke delivery | AcceptedQueued is followed by one completion with the expected result |
| Listener exception | Failure is converted to the documented EventResult |
| Lifecycle | Snapshot and shutdown expose the documented states |
| Post-shutdown publication | Work is not accepted after the bus stops |

A test may combine closely related assertions when doing so improves clarity, but it must not combine unrelated subsystems merely to reduce the number of source files.

## 5. Test fixtures and event types

Test event types must be small, purpose-built, and local to the test translation unit unless a shared fixture is genuinely required by multiple EventBus tests.

Recommended fixture categories:

- A simple value event with one or two primitive fields.
- A schema-validated event with one valid and one invalid payload.
- A listener-failure event.
- A separate event type for asynchronous smoke delivery.
- A blocker/gate event only when a focused async contract needs deterministic coordination.

Fixture requirements:

- Avoid global mutable state.
- Avoid reusing one event type for scenarios with different schema or routing identities.
- Use distinct consumer IDs when testing consumer-scoped metrics or admission.
- Use stable, human-readable test schema names and owner names.
- Keep payloads small and deterministic.
- Do not use random values unless the seed is fixed and reported.
- Do not make tests depend on the current clock, locale, filesystem, network, or machine-specific paths unless the scenario explicitly owns that dependency.

A test event must not masquerade as a production domain event. Test schema names should live under a clear test namespace.

## 6. Determinism and synchronization requirements

Determinism is a correctness requirement, not a performance preference.

- Synchronous tests must use the return from Publish as the completion boundary.
- Asynchronous tests must wait for an explicit completion signal.
- Every wait must have a finite deadline based on steady_clock or a future wait operation.
- A timeout must fail with a diagnostic that identifies the scenario and expected signal.
- Busy loops must have a deadline, a bounded iteration count, or be replaced with a condition variable/future.
- A worker callback must never be the only location that can release a gate if an earlier assertion can abort the test.
- Gates must be released by RAII cleanup or an equivalent scope guard.
- Shared values accessed by more than one thread must use atomics with appropriate ordering, a mutex, or a promise/future synchronization edge.
- Atomic counters must use explicit memory-ordering where the test depends on publication/observation ordering; otherwise the default sequentially consistent behavior is acceptable.
- A test must not use arbitrary sleeps as proof that an asynchronous action has happened.
- The test must not rely on a particular operating-system scheduler, CPU count, or worker wake-up order.
- A timeout must be generous enough for supported CI hosts but short enough to prevent a hung test from stalling the suite indefinitely.

For race-sensitive assertions, define the allowed outcomes from the documented linearization point. Do not assert a particular winner when the public contract intentionally permits either ordering.

## 7. Thread safety and memory safety of the test itself

The test harness must be at least as disciplined as the production code it verifies.

- Do not read a non-atomic counter from the test thread while a worker writes it.
- Do not capture stack references in callbacks that may outlive their scope.
- Do not destroy a promise, mutex, condition variable, or captured state while a callback can still access it.
- Do not let a future be waited on after its promise may have been destroyed.
- Do not allow an exception to escape a std::thread entry point.
- Join every explicitly created thread before leaving its scope.
- Do not detach test threads.
- Retain subscription handles for the full intended lifetime.
- Release subscriptions before destroying callback-owned state.
- Do not call EventBus destruction while test callbacks are still using referenced local objects.
- Ensure the bus is shut down before the fixture state it may access is destroyed.

Use RAII for EventBus, subscription handles, thread ownership, and temporary resources. Cleanup must not depend on the success path alone.

## 8. Assertions and failure reporting

The test executable must never report success when its checks have been compiled out.

The CMake target must keep assertions enabled in all supported build configurations, including Release, and the test source must not rely on side effects inside assert expressions.

Preferred pattern:

1. Execute the operation and store its result.
2. Assert the expected status.
3. Assert the expected delivered count.
4. Assert the independently observed callback state.

Never write a publication, registration, shutdown, promise fulfillment, or other required side effect only inside an assert expression. This prevents NDEBUG from silently removing the operation and invalidating the test.

Assertions must be specific. Prefer checking exact EventStatus, exact callback count, exact ordering, and exact terminal state over generic truthiness.

When the project retains assert-based standalone tests, compile the target with the repository's explicit assertion-enabling flags. If a common test assertion helper is introduced, it must remain lightweight, deterministic, and owned by the EventBus test directory.

A failure should identify the contract scenario. Avoid one enormous main function whose only diagnostic is a source line number. Small named test functions and a clear runner are preferred, provided the project does not acquire an unnecessary third-party test-framework dependency.

## 9. Separation from neighboring test executables

EventCoreTests must remain complementary to the rest of the EventBus test suite.

| Test executable | Exclusive or primary responsibility |
|---|---|
| EventBusFacadeCompatibilityTests | Supported public facade and compatibility entry points |
| EventMetricsTests | Metric values, counter/gauge semantics, snapshot consistency |
| EventMiddlewarePipelineTests | Middleware phases, order, capabilities, continuation and result integrity |
| EventHistoryTests | In-memory event history behavior |
| EventRoutingContractTests | Route rules, schema policy, tenant/project/channel matching and explainability |
| EventFailureRecoveryTests | Failure-handler and recovery contracts |
| EventQueueTests | Queue capacity, overflow and admission semantics |
| EventRetrySchedulerTests | Retry scheduling, due-time and scheduler lifecycle |
| EventDeliveryExecutorTests | Delivery executor and retry integration |
| EventJournalTests | Journal append, replay, corruption and durability contract |
| EventAuditStoreTests | Audit record persistence and integrity |
| EventDeadLetterStoreTests | Dead-letter persistence, retention and recovery |
| EventSubscriptionLifecycleTests | Subscription handle lifecycle, move/reset, callback retirement and lifecycle races |
| EventSecurityTests | Authentication, authorization, confidentiality and security policy |
| EventOutboxTests | Outbox transaction, acknowledgement and retry boundaries |
| EventCheckpointStoreTests | Checkpoint persistence and recovery |
| EventDurabilityTests | Durable delivery and replay guarantees |
| DistributedEventTests | Distributed event semantics and envelope handling |
| DistributedReliabilityTests | Distributed retry, acknowledgement and failure recovery |
| DistributedOutboxRetryWorkerTests | Distributed outbox retry worker behavior |
| DistributedOutboxSenderTests | Outbox sender contract |
| DistributedSecurityProviderTests | Distributed security provider behavior |
| TransactionalConsumerTests | Transactional consumer semantics |
| EventSchemaRegistryPersistenceTests | Schema registry persistence and compatibility |
| EventBinaryPropertyTests | Binary codec properties and malformed input coverage |
| DistributedTcpTransportTests | TCP transport behavior on supported non-Windows platforms |
| DistributedProcessIntegrationTests | Cross-process integration |
| EventConcurrencyTests | Concurrent publication, queue/consumer contention, snapshot races and shutdown races |

EventCoreTests may call public APIs that are also covered elsewhere, but it must not absorb those executables' specialized matrices. If a scenario grows into a separate subsystem test, move it to the owning executable and keep at most a concise core smoke assertion here.

In particular, retry policy validity, retry delay monotonicity, dead-letter queue insertion, and distributed frame encoding/decoding are not core publish/subscribe assertions. Their detailed verification belongs to the retry, dead-letter, and binary/distributed test owners.

## 10. CMake and CTest contract

The target must be declared by the EventBus test owner in:

\`Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt\`

Required build behavior:

- The executable is named \`EventCoreTests\`.
- Its source is \`EventCoreTests.cpp\`.
- It links privately to \`GPlatform::Events\`.
- It compiles as C++20.
- It receives the same supported warning policy as sibling EventBus tests.
- It receives the selected EventBus sanitizer profile through the owning helper.
- Assertions remain enabled in every configuration.
- It is registered only when \`GPLATFORM_EVENTS_BUILD_TESTS\` is enabled.
- Its CTest name remains stable and namespaced: \`GPlatform.Events.EventCoreTests\`.
- It does not become part of the production library or install/export package.
- It does not require network access, a running service, external credentials, or generated assets.

The module's sanitizer selection must be applied consistently. The test must be suitable for the supported AddressSanitizer and UndefinedBehaviorSanitizer profiles. ThreadSanitizer should be used where the compiler/platform combination supports it; unsupported combinations must fail or be excluded through the owning CMake policy with an explicit reason, never silently treated as a pass.

The test source must not add ad hoc compiler flags that conflict with the EventBus sanitizer helper or repository CRT policy.

## 11. Required verification profiles

The test must be independently selectable and part of the normal EventBus correctness suite.

| Profile | Required evidence |
|---|---|
| Normal EventBus tests | EventCoreTests compiles, is registered, and passes |
| Assertions enabled | Release configuration still executes every required check |
| AddressSanitizer | No invalid access, use-after-free, double free, or related memory defect in the exercised paths |
| UndefinedBehaviorSanitizer | No undefined behavior in the exercised paths |
| ThreadSanitizer where supported | No data race in the exercised async smoke path |
| Repeated execution | No order dependence, leaked worker, intermittent timeout, or stale global state |
| Supported compiler matrix | MSVC and supported GCC/Clang configurations compile without compiler-specific assumptions |
| CTest selection | The target is selectable by its stable CTest name and EventBus label |

A successful compile is not a passing test. A registered CTest entry is not evidence that it ran. A skipped sanitizer profile is not evidence that the sanitizer passed.

## 12. Acceptance criteria

EventCoreTests.cpp is acceptable only when all of the following are true:

1. Its scope is the essential public EventBus core contract.
2. Every test event has a deliberate schema identity or an explicit local-only rationale.
3. Valid schema registration and invalid payload rejection are both verified.
4. A schema rejection is proven not to invoke a listener.
5. Synchronous publication verifies exact status, delivered count, and callback effects.
6. No-subscriber behavior is explicit and tested.
7. Subscription priority is verified by exact callback order.
8. One-shot behavior is verified across multiple publications.
9. Basic asynchronous acceptance is distinguished from terminal completion.
10. Async completion is awaited with a bounded deadline and verified exactly once.
11. Listener exceptions are surfaced as documented delivery failures.
12. Lifecycle state and post-shutdown behavior are checked through public APIs.
13. No assertion contains a required side effect.
14. No shared state is accessed without synchronization.
15. Every callback, thread, subscription, and EventBus has a safe lifetime and deterministic cleanup.
16. No unbounded wait or arbitrary sleep is used as a correctness condition.
17. The test does not duplicate the specialized ownership of neighboring test executables.
18. CMake keeps the target opt-in, C++20, assertion-enabled, sanitizer-aware, and CTest-discoverable.
19. The test passes repeatedly on the supported toolchain matrix.
20. The test remains independent of higher-level GPlatform systems.

## 13. Prohibited test patterns

The following patterns are not acceptable:

- Side effects inside assert expressions.
- Unbounded spin loops waiting for a worker or callback.
- Arbitrary sleeps used to infer completion.
- Detached threads or callbacks outliving fixture state.
- Unsynchronized shared counters or flags.
- Tests that pass because NDEBUG removed their assertions.
- Tests that depend on a specific worker scheduling order.
- Tests that use private implementation headers to bypass the public API.
- Tests that infer delivery from AcceptedQueued alone.
- Tests that treat every successful EventResult as Delivered.
- Tests that use compiler-specific RTTI names as durable schema identities.
- Tests that silently enable unregistered events globally.
- Tests that swallow listener exceptions without checking the resulting status.
- Tests that duplicate the queue, routing, middleware, retry, persistence, security, concurrency, or distributed protocol suites.
- Tests that depend on network services, credentials, user data, or machine-local paths.
- Tests that leave a bus running or a callback blocked when a scenario exits.

## 14. Diagnostics and observability

When a scenario fails, the failure should make it possible to distinguish:

- Configuration rejected unexpectedly.
- Schema registration failed.
- Schema validation accepted invalid payload.
- Listener invoked despite validation rejection.
- Wrong callback order.
- Wrong one-shot invocation count.
- Publication result inconsistent with observed delivery.
- Async admission rejected unexpectedly.
- Async completion timed out or completed more than once.
- Listener exception not converted to a failure result.
- Bus did not reach the expected lifecycle state.
- Work was accepted after shutdown.

Diagnostics must avoid printing payloads or context fields that could contain confidential data. Test fixtures should use synthetic values only.

## 15. Maintenance rules

Whenever the public EventBus contract changes:

1. Update this specification if the externally observable contract changes.
2. Update EventCoreTests.cpp to prove the new or changed core behavior.
3. Update the owning EventBus README and the relevant focused test specification when responsibility changes.
4. Keep the test inventory in \`tests/README.md\` aligned with the CMake target list.
5. Keep the public include and target names aligned with the EventBus export contract.
6. Search for duplicate or conflicting coverage before adding another test executable.
7. Keep implementation-specific assumptions out of this public contract document.
8. Record platform-specific exclusions and the reason for each exclusion.

A test must be removed only when its public contract is removed or when its responsibility is transferred to a clearly identified owner test. Deleting a test merely because it is inconvenient or flaky is not an acceptable maintenance strategy; first identify and correct the underlying nondeterminism or contract ambiguity.

## 16. Definition of done

The file is complete when it is a compact but high-confidence regression boundary for EventBus's fundamental local behavior, with clear ownership, deterministic fixtures, precise result assertions, safe asynchronous coordination, explicit lifecycle checks, and no duplicate subsystem responsibilities.

The specification describes the intended quality bar. It does not assert that the current implementation already satisfies it.