# GraphEventsTests.cpp — Target Test Specification

> **Document type:** Normative engineering specification for the test file  
> **Owning level:** Level 1 — Foundation  
> **Owning subsystem:** DependencyGraph / GraphEventBus  
> **Test source:** `Subsystems/tests/GraphEventsTests.cpp`  
> **Implementation under test:** `Subsystems/src/GraphEvents.cpp`, together with the event and snapshot contracts in `Subsystems/include/GPlatform/DependencyGraph/Graph.hpp` and `GraphEvents.hpp`  
> **CMake test:** `GPlatform.DependencyGraph.GraphEvents`  
> **CMake executable:** `gplatform_dependency_graph_GraphEvents_tests`

This document defines what the test must prove when the event subsystem reaches its intended production contract. It is not a claim that every requirement below is already implemented. The current source is deliberately distinguished from the target contract so that planned guarantees are not mistaken for verified behavior.

---

## 1. Purpose and ownership

`GraphEventsTests.cpp` is the focused behavioral test suite for the publication, subscription, queuing, dispatch, delivery bookkeeping, retry, and event-description behavior exposed by `GPlatform::DependencyGraph::GraphEventBus` and the `SubscribeGraphEvents` / `DispatchGraphEvents` convenience functions.

The test must establish that:

1. a committed graph change produces an event describing the exact committed transition;
2. event identity and ordering are stable and traceable to the owning `SnapshotStore`;
3. subscriptions have safe, deterministic lifetime semantics;
4. dispatch is bounded, serialized according to its documented contract, and does not invoke user callbacks while holding internal state locks;
5. one subscriber's exception does not corrupt the event or silently acknowledge its delivery;
6. retry and per-subscriber delivery bookkeeping behave predictably;
7. event history, pending work, and callback-visible data remain internally consistent;
8. event delivery never changes the result of an already successful graph commit;
9. the test remains deterministic, isolated, and independent of unrelated subsystems.

The test owns verification of the event-bus contract. It must not become a second implementation test suite for graph validation, dependency resolution, graph analysis, trust-policy evaluation, or audit-trail storage. Those systems may be used to construct valid graph transitions or to verify a narrow integration boundary, but their detailed behavior belongs to their own tests.

## 2. Architectural boundaries

The event path has distinct responsibilities:

| Component | Required responsibility | What this test verifies |
|---|---|---|
| `Transaction` | Build and submit a proposed graph state | Use valid transactions to create observable transitions |
| `SnapshotStore` | Atomically publish a validated immutable snapshot and assign its revision | Commit-to-event correspondence and commit independence |
| `GraphEvent` | Immutable description of one committed transition | Identity, revisions, context, provenance, and change sets |
| `GraphEventBus` | Own subscribers, event history, pending deliveries, and dispatch bookkeeping | Subscription, queue, dispatch, retry, and concurrency semantics |
| `GraphEvents.hpp` | Public convenience API | Forwarding behavior and default dispatch limit |
| `GraphAuditTrail` | Record audit information independently of callback delivery | Only a narrow assertion that event dispatch does not rewrite audit/commit outcomes |
| Consumer | React to an event and, where necessary, read the referenced snapshot | Callback isolation and consumer-visible event correctness |

The event bus is an in-process notification mechanism. A successful in-memory dispatch is not proof of durable delivery across process termination, consumer-side processing completion, or exactly-once side effects. Tests must not claim those guarantees unless a durable journal, acknowledgement protocol, and recovery implementation are actually introduced and tested.

No Level 1 event test may depend on Level 2–10 application services, UI state, renderer state, editor processes, external services, or network access.

## 3. Event contract to be verified

The public `GraphEvent` currently exposes these semantic fields:

- `id`: identity of the committed event.
- `previous_snapshot_id`: snapshot from which the transition began.
- `snapshot_id`: newly committed snapshot.
- `revision`: committed snapshot revision.
- `logical_time`: logical ordering value; do not interpret it as wall-clock time.
- `context`: context of the resulting snapshot.
- `source`: compatibility/primary source where available.
- `sources`: unique provenance sources contributing to the change.
- `changed_node_ids` and `removed_node_ids`.
- `changed_edge_ids` and `removed_edge_ids`.
- `context_changed`: whether the graph context changed.

### 3.1 Identity and snapshot linkage

For each successful non-conflicting commit that publishes a new snapshot:

- exactly one logical event must be created for that transition;
- the event ID must be non-empty and unique within its documented identity scope;
- `previous_snapshot_id` must identify the exact base snapshot;
- `snapshot_id` must equal the newly committed snapshot ID;
- `revision` must equal the committed snapshot revision;
- `logical_time` must follow the documented logical-clock rule;
- event order must be based on store revision/order, not callback scheduling or wall-clock timing.

Tests must compare event values with the actual before/after snapshots, not with guessed string formats, except where a stable public format is explicitly made part of the API contract.

A failed validation, rejected authorization, rollback, or revision-conflicted commit must not publish a success event. A no-op commit policy must be explicitly specified: either it produces a revision and event describing an empty transition, or it is rejected/optimized without publication. Tests must lock down whichever policy the implementation adopts.

### 3.2 Exact change-set semantics

The event must describe the transition from the previous snapshot to the new snapshot:

- newly added nodes appear in `changed_node_ids`;
- modified nodes appear in `changed_node_ids`;
- deleted nodes appear in `removed_node_ids`;
- newly added or modified edges appear in `changed_edge_ids`;
- deleted edges appear in `removed_edge_ids`;
- unchanged entities do not appear in any changed/removed list;
- an entity cannot be both changed and removed in the same transition;
- each list is duplicate-free and deterministically ordered;
- a change to context is represented by `context_changed`, even when no node or edge changes;
- context-only changes must not fabricate changed nodes or edges;
- a node/edge whose semantic fields change must be detected even if its identifier remains constant.

Node comparisons must account for all semantically relevant fields: kind, label, version, provenance, properties, and constraints. Edge comparisons must account for endpoints, relationship type, provenance, reason, properties, and constraints. Constraint comparison must be semantic and independent of incidental vector ordering when constraint identity defines equivalence.

Tests should cover each meaningful field family with focused cases. Do not create one enormous assertion that makes it impossible to identify which field was omitted from change detection.

### 3.3 Provenance

For every changed or removed node/edge, the event's source collection must include the provenance required by the event contract. When an existing entity is modified, both the previous and new provenance may be relevant and must be retained according to the documented rule.

The tests must verify:

- source identity is compared using the complete documented source identity;
- duplicate sources are removed;
- source collection order is deterministic;
- empty/invalid source values are not fabricated into valid provenance;
- `source` has the documented relationship to `sources` (for example, the first canonical source when the collection is non-empty);
- node and edge provenance are both represented;
- removed entities contribute their previous provenance.

Do not test source trust policy internals here. Use valid, controlled source fixtures.

## 4. Subscription lifecycle contract

A subscription is an RAII resource. The test suite must establish:

1. a valid callback can subscribe successfully;
2. an empty callback is rejected and does not create a phantom target;
3. subscriptions are independently identified;
4. subscription handles are move-only if that remains the public contract;
5. moving a handle transfers ownership and leaves the moved-from handle inert;
6. move assignment first releases the destination's previous subscription safely;
7. explicit `Reset()` is safe to call more than once;
8. destruction unregisters the callback;
9. a subscription whose bus state has expired can be destroyed/reset safely;
10. resetting one subscription does not remove or affect another subscriber.

### 4.1 Publication-time target membership

The intended contract must explicitly answer whether an event targets subscribers present at publication time or dispatch time. The current implementation captures subscriber IDs into the pending event during `Publish`; therefore the tests should preserve and verify publication-time membership:

- a subscriber active when an event is published is a target;
- a subscriber added after publication does not receive that older event;
- a subscriber removed before its delivery is skipped and its target is resolved without leaving the event permanently pending;
- subscribers added for later events receive later events normally.

If this policy changes, update the contract and tests together. Do not leave target membership as an accidental consequence of vector/map operations.

### 4.2 Reset and in-flight callbacks

The API must document whether `Reset()` merely prevents future callback lookup or also waits for an already-running callback. The target behavior must be safe and deadlock-free, including reset from within the callback itself.

Tests must distinguish:
- reset before dispatch begins;
- reset while another thread is dispatching;
- reset from the callback currently being invoked;
- destruction of the subscription handle while dispatch work is already captured.

Do not write a timing-sensitive sleep-based test and call it proof of synchronization. Use barriers, latches, promises/futures, or other explicit coordination with bounded timeouts.

## 5. Dispatch and delivery semantics

### 5.1 Callback execution

Callbacks must execute without holding the event-bus state mutex or the snapshot-store mutex. This is essential because callbacks may inspect history, query pending count, subscribe/unsubscribe, publish another graph transaction, or call dispatch recursively.

The tests must verify that:

- callback invocation can safely call read-only bus inspection methods;
- callback invocation can safely perform a new graph commit if reentrant publication is supported;
- callback exceptions are contained by the dispatcher;
- one callback's failure does not prevent unrelated subscribers from being attempted;
- a callback is not invoked concurrently with itself unless the contract explicitly permits that;
- callback-visible event data remains valid for the full callback duration;
- the dispatcher does not expose mutable access to the event.

A callback that invokes `DispatchGraphEvents` recursively must not deadlock. If nested dispatch is intentionally rejected, the return value and remaining pending state must be deterministic and documented.

### 5.2 Dispatch serialization

The current implementation uses a dispatch mutex acquired with try-lock semantics. The target tests must establish the public contract for simultaneous dispatch calls:

- only one dispatcher processes a bus at a time;
- a competing dispatch call returns the documented non-blocking result (currently zero) rather than entering concurrently;
- the competing call must not consume, duplicate, or lose pending work;
- after the active dispatch completes, a subsequent dispatch can process remaining work.

Use deterministic thread coordination rather than relying on the scheduler to produce a race.

### 5.3 Maximum work limit

The `maximum_events` argument limits event work, not necessarily the number of callback invocations. The API must state this distinction. Tests must prove:

- zero maximum performs no callback and leaves pending work intact;
- a positive limit processes no more than that many queued events in one dispatch pass;
- the default public wrapper limit is 64;
- remaining work stays pending and can be dispatched in later calls;
- multiple subscribers to one event do not accidentally cause the event limit to be interpreted as a callback limit;
- the return value is defined precisely (the current implementation counts successful callback deliveries).

The suite must avoid assuming that `DispatchGraphEvents(store)` returns the number of events when the implementation actually reports successful callback invocations.

### 5.4 Delivery and pending state

For a pending event with a captured target set:

- each target is acknowledged at most once after successful callback completion;
- a target that throws remains eligible for retry;
- an already successful target is not called again when another target fails;
- an unregistered target is resolved according to the cancellation policy;
- the event is removed from pending only when all captured targets are resolved;
- an event with no targets is not left permanently pending;
- pending count reflects event records, not individual outstanding callbacks;
- history and pending queue have distinct meanings.

The tests must include at least two subscribers where one succeeds and another throws, proving that retry is isolated to the failed target rather than replaying successful deliveries.

## 6. Exception and retry policy

The current dispatcher catches callback exceptions and leaves the corresponding target unacknowledged for a later dispatch. The current API does not expose a retry limit, backoff, dead-letter queue, or per-target failure diagnostics. Tests must not assert that such facilities exist.

The intended in-process retry contract should specify:

- whether all exception types are contained, including non-`std::exception` throws;
- whether retry occurs only on a later explicit dispatch call;
- whether retries are immediate or delayed;
- whether there is a maximum attempt count;
- how terminal failure is represented;
- how a caller can inspect failure information;
- whether a failed subscriber can block later events for that same subscriber;
- whether ordering is preserved across retries.

At minimum, test:
1. first callback attempt throws, event remains pending;
2. second attempt succeeds, target becomes delivered;
3. successful targets are not repeated;
4. repeated failures do not corrupt history or event identity;
5. callback exceptions do not escape `DispatchPending`;
6. a later unrelated event can still be processed according to the ordering policy.

If bounded retries, dead-letter handling, backoff, or diagnostics are later implemented, add direct tests for their exact state transitions. Do not simulate those features by inspecting private implementation fields.

## 7. History contract

`History()` returns the event history, while `PendingCount()` describes queued delivery work. They must not be conflated.

The suite must establish:

- each accepted publication appears once in history;
- history preserves the documented publication/revision order;
- history remains available after an event leaves the pending queue;
- dispatch success or failure does not mutate the semantic event payload in history;
- duplicate publication with the same event ID follows the documented idempotency policy;
- a subscriber added after publication does not retroactively become a target unless replay is explicitly added as a separate API;
- callers receive a safe value snapshot, not mutable access to internal history storage.

History retention is currently in-memory and unbounded. Tests should verify current semantics without pretending history is durable or bounded. If retention/compaction is introduced, tests must cover its explicit policy and observable loss markers.

## 8. Commit/publication boundary

A graph commit and callback delivery are separate outcomes.

The test must prove that:
- successful commit publishes the new snapshot even if a callback throws;
- dispatch failure never changes the already returned successful commit result;
- failed commit does not publish an event;
- event metadata references the exact committed snapshot;
- a commit with no subscribers still follows the documented history policy;
- event publication failure, if injectable, cannot cause the store to report that a committed snapshot was rolled back;
- audit recording and event notification remain separate responsibilities.

The suite must not rely on private mutation of the store to simulate event-publish failure. If fault injection becomes necessary, use a narrow test seam with no production-only behavior change.

## 9. Required test matrix

The final test file should contain named test functions or clearly separated sections for the following cases.

| Area | Required cases | Expected proof |
|---|---|---|
| Basic subscription | one subscriber, multiple subscribers, empty callback | Only valid registered callbacks become targets |
| Basic publication | add node, update node, remove node | Exact event and snapshot linkage |
| Edge changes | add, update endpoints/type/metadata, remove | Correct edge change sets |
| Context changes | context-only, context plus node update, unchanged context | Exact `context_changed` semantics |
| Provenance | add, modify, remove; node and edge sources; duplicate sources | Complete, unique, deterministic source set |
| Identity | consecutive commits, distinct stores, failed commit | Unique event identity and correct revision linkage |
| Change-set correctness | unchanged entities, each semantic field family, no overlap | No missed or spurious IDs |
| Retry | throw once then succeed; persistent throw; non-standard exception | Correct pending and retry state |
| Subscriber isolation | one success and one failure | Successful target is not redelivered |
| Unsubscription | reset before dispatch, reset twice, destruction, move | Safe RAII and target resolution |
| Target capture | subscribe after publish; unsubscribe after publish | Publication-time membership policy |
| Dispatch bounds | zero, one, default, more than one queued event | Correct event limit and remaining work |
| Reentrancy | callback reads history/count, publishes, subscribes, resets | No internal-lock deadlock |
| Concurrent dispatch | two dispatchers coordinated by barriers | Serialized dispatch and no duplicate/lost work |
| Concurrent publish | commits while callbacks execute | Store remains consistent; callbacks do not hold store lock |
| History | before dispatch, after success, after failure | History independent of pending delivery |
| Commit isolation | callback throws after commit; invalid transaction | Commit result and event result remain separate |
| Empty/no-op transition | explicitly defined policy | No ambiguous event behavior |
| Lifetime | bus/store/subscription destruction order | No dangling access or use-after-free |

Every row should map to one or more concrete test functions. A single smoke test is not sufficient coverage.

## 10. Fixture and test implementation standards

### 10.1 Valid graph fixtures

Create small helper functions for:
- a valid `Source` with stable test-owned identifiers;
- a valid `Node`;
- a valid `Edge` whose endpoints exist;
- a committed initial snapshot;
- a transaction helper that checks each operation and commit result.

Use distinct store instances for independent scenarios. Avoid sharing mutable state between tests unless the scenario explicitly tests cross-event ordering.

### 10.2 Assertions must execute in every configured test build

The current CMake test target explicitly undefines `NDEBUG` (`/UNDEBUG` on MSVC and `-UNDEBUG` elsewhere), so `assert` is currently active for this test target. Preserve this property if assertions remain in use.

However, never put operations with side effects solely inside `assert`, such as:

```cpp
assert(transaction.AddNode(node));
```

In a build where assertions are disabled, the operation itself would disappear. Prefer executing the operation first and then checking its result, or use a test assertion helper whose expression is always evaluated.

A failure must produce a non-zero process exit code and identify the failing condition. Avoid silent early returns, swallowed setup failures, or success-shaped fallback values.

### 10.3 Determinism

- No arbitrary sleeps as the primary concurrency synchronization mechanism.
- No dependence on real wall-clock timestamps.
- No random graph generation unless the seed is fixed and reported.
- No network, disk, environment variables, external services, or user data.
- Use bounded waits in concurrency tests and fail with a diagnostic on timeout.
- Compare complete collections when order or membership is part of the contract.
- Keep test IDs unique within a scenario and meaningful in failure output.

### 10.4 Test structure

Recommended source layout:

1. Includes and namespace.
2. Assertion/check helpers and valid source/node/edge builders.
3. Basic event fixture helpers.
4. Event identity and snapshot linkage tests.
5. Node/edge/context change-set tests.
6. Provenance tests.
7. Subscription lifecycle tests.
8. Dispatch limit and pending-state tests.
9. Exception/retry and subscriber-isolation tests.
10. History and idempotency tests.
11. Reentrancy and concurrency tests.
12. Commit/publication boundary tests.
13. `main()` invoking every test group.

Keep helpers local to this translation unit unless a genuinely shared test fixture is required by multiple suites. Do not create production APIs solely to make an assertion easier.

## 11. Current implementation observations (baseline, not acceptance)

The source currently shows the following behavior. These observations help reviewers understand the starting point; they are not a substitute for running the test.

- `GraphEventBus::Subscribe` ignores an empty callback and assigns monotonically increasing in-process subscription IDs.
- `Subscription` is move-only, unregisters on destruction, and `Reset()` removes its callback from shared bus state when that state still exists.
- `Publish` deduplicates by event ID, appends to in-memory history, captures current subscriber IDs, and queues pending work only when targets exist.
- `DispatchPending` uses a try-lock dispatch mutex, snapshots a bounded prefix of pending events, invokes callbacks outside the state mutex, catches exceptions, and marks successful targets delivered.
- Failed callbacks remain eligible for a later dispatch; the current implementation does not expose attempt counts publicly.
- The dispatch return value counts successful callback deliveries, not distinct event records.
- Pending records are erased when all captured targets are marked delivered/resolved.
- `History()` returns a copy of in-memory history; no persistence or retention limit is present in this implementation.
- `GraphEvents.hpp` provides a default maximum of 64 events for `DispatchGraphEvents`.
- The existing test exercises a one-time callback exception/retry and a context-plus-node update.

The present test is only a smoke-level slice of the contract. It does not yet establish multi-subscriber isolation, event field completeness, edge changes, removal semantics, subscription move/destruction behavior, dispatch bounds, reentrancy, concurrent dispatch, concurrent commits, history semantics, duplicate event handling, or a broad commit-failure boundary.

Reviewers must also inspect the current `SnapshotStore::Publish` implementation whenever event publication changes. In particular, the atomicity and synchronization boundary between publishing `current_`, recording audit data, and calling `events_.Publish` must remain race-free. Tests should detect observable races through supported public behavior; do not encode private implementation ordering as a public guarantee.

## 12. CMake ownership and invocation

The test is already registered by the `GraphEvents` entry in the `foreach` list in:

`Levels/Level_1_Foundation/DependencyGraph/Subsystems/CMakeLists.txt`

The target is linked to `GPlatformDependencyGraphCore`, compiled as C++20, and built with warnings enabled. The target currently forces assertions active and registers the CTest name:

`GPlatform.DependencyGraph.GraphEvents`

Do not add a second executable or duplicate CTest registration for this file.

Build the focused test from an already configured build directory:

```bash
cmake --build <build-dir> --target gplatform_dependency_graph_GraphEvents_tests
```

Run only this test:

```bash
ctest --test-dir <build-dir> -R '^GPlatform\\.DependencyGraph\\.GraphEvents$' --output-on-failure
```

Run the broader DependencyGraph unit group when changing shared snapshot or event behavior:

```bash
ctest --test-dir <build-dir> -L dependency-graph --output-on-failure
```

A command listed here is a verification procedure, not evidence that it has been executed. Record compiler, generator, configuration, command, exit code, and relevant output when reporting a real test run.

## 13. Explicit non-goals

This file must not:

- test graph algorithms already owned by `GraphAnalysisTests.cpp`, `CycleAnalyzerTests.cpp`, or related suites;
- duplicate the full audit-trail test suite in `GraphAuditTests.cpp`;
- test dependency resolution or schema validation as its primary purpose;
- claim durable delivery, exactly-once processing, or crash recovery from an in-memory queue;
- claim consumer-side work completed merely because a callback returned;
- require a background worker if the public contract remains explicitly/manual-dispatch;
- use sleeps, network calls, external processes, or platform-specific UI;
- test private members by exposing them to production consumers;
- mutate production behavior to make tests pass;
- describe unimplemented retry policies, metrics, filters, backpressure, or dead-letter handling as existing features.

## 14. Acceptance criteria

`GraphEventsTests.cpp` is considered complete only when all applicable items below are satisfied:

- [ ] Every successful commit produces the documented event transition exactly once.
- [ ] Failed, rolled-back, unauthorized, and revision-conflicted transactions do not emit success events.
- [ ] Snapshot IDs, revision, logical time, and event identity are correct.
- [ ] Node, edge, context, and provenance change sets are exact and deterministic.
- [ ] Subscription registration, move, reset, destruction, and expired-state behavior are covered.
- [ ] Publication-time subscriber membership is tested and documented.
- [ ] Dispatch limits and return-value semantics are tested.
- [ ] Callback execution occurs outside internal locks and is safe under documented reentrancy.
- [ ] Concurrent dispatch cannot duplicate or lose deliveries.
- [ ] One subscriber's exception does not prevent independent subscribers from progressing.
- [ ] Retry affects only unresolved targets and does not replay successful deliveries.
- [ ] History remains distinct from pending work and is stable after dispatch.
- [ ] Commit success remains independent of callback success.
- [ ] No test depends on timing luck, external state, or nondeterministic data.
- [ ] Test operations are not hidden inside disabled assertions.
- [ ] The existing CMake target is used exactly once and the focused CTest passes.
- [ ] Related DependencyGraph regression tests pass after shared behavior changes.
- [ ] Documentation claims are limited to behavior verified by implementation and executed tests.

## 15. Maintenance rule

Whenever `GraphEvent`, `GraphEventBus`, `SnapshotStore::Publish`, subscription lifetime, dispatch policy, or CMake registration changes:

1. identify the owner of the changed contract;
2. update the implementation and focused tests together;
3. update this document if observable behavior or guarantees change;
4. preserve the boundary between in-memory notification and durable event processing;
5. run the focused test and the relevant regression group;
6. report only verification that was actually performed.

**Governing principle:** an event test is strong when it can detect a missing change, a false change, a duplicated callback, a lost pending delivery, an unsafe subscription lifetime, a lock-induced deadlock, or a false claim that notification failure undid a committed snapshot. It must prove the observable contract, not merely demonstrate that one callback can be called.
