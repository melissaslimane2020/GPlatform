# EventFilter.hpp — Typed Predicate Filtering Contract

> **Document type:** Normative design and public API contract  
> **Owning level:** Level 1 — Foundation  
> **Owning system:** EventBus  
> **Canonical header:** \`include/GPlatform/Events/EventFilter.hpp\`  
> **Canonical include:** \`<GPlatform/Events/EventFilter.hpp>\`  
> **Namespace:** \`GPlatform::Events\`  
> **Language baseline:** C++20  
> **Primary standard-library dependency:** \`<functional>\`  
> **Status:** Defines the intended contract for the public typed event-filter abstraction. It is a target contract, not a claim that every behavior, integration point, or test described here is already implemented.

## 1. Purpose

\`EventFilter.hpp\` defines a small, reusable, type-safe predicate wrapper for deciding whether a value of a particular event payload type satisfies an application-supplied condition.

An event filter answers one question:

> Given this value, does it satisfy the predicate represented by this filter?

It does not decide whether an event is authorized, valid under its schema, routable, accepted by the EventBus, persisted, scheduled, or successfully delivered. Those decisions belong to their respective owning contracts.

The abstraction is intentionally generic. It can evaluate an event payload type \`T\` without knowing how that value was produced or whether it is currently inside an EventBus publication operation. It must remain usable as a lightweight value-level component and must not require an EventBus instance, worker, queue, registry, storage service, or network connection.

The filter is a selection aid, not a security boundary and not a replacement for the EventBus routing and subscription policies.

## 2. Architectural ownership and boundaries

The canonical owner is Level 1 Foundation / EventBus. The public namespace is \`GPlatform::Events\`.

The responsibilities surrounding filtering remain separated:

| Component or contract | Owns |
|---|---|
| \`EventFilter<T>\` | Evaluation of one typed, caller-provided predicate against a value of type \`T\`. |
| \`EventContext\` | Event identity, origin, tracing, classification, and routing metadata. |
| \`EventSubscriptionOptions\` | Declarative subscription scope such as channel, source, tenant, workspace, and project. |
| \`EventRouter\` | Event-type route policy, policy versions, route decisions, and route-policy evidence. |
| \`EventSchemaRegistry\` / \`EventSchema<T>\` | Schema identity, version, structural validation, compatibility, and schema-level consumer constraints. |
| \`EventBus\` | Publication, subscription lifecycle, admission, policy orchestration, dispatch, and delivery outcomes. |
| \`EventMiddlewarePipeline\` | Explicit middleware stages, their capabilities, and their execution/result contract. |
| Producer and consumer domains | Business meaning and domain-specific selection rules. |

A filter may be used by a caller to narrow a candidate set after the relevant security and routing policies have been applied. It must never widen a set that a router, access controller, schema policy, or subscription contract has denied.

### 2.1 What the filter owns

- A predicate callable whose input is \`const T&\`.
- Replacement of the currently configured predicate.
- Removal of the predicate.
- Evaluation of a value against the configured predicate.
- The neutral behavior used when no predicate is configured.

### 2.2 What the filter does not own

It must not own or perform:

- subscriber registration, discovery, identity, or lifecycle;
- event publication, dispatch, callback invocation, or queue admission;
- route-policy evaluation or route-policy persistence;
- authentication, authorization, access-control decisions, or tenant isolation;
- schema registration, schema validation, or schema compatibility checks;
- event mutation, enrichment, serialization, persistence, replay, or transport;
- retry, dead-letter handling, acknowledgement, or delivery guarantees;
- logging, metrics, tracing export, audit storage, or hidden background work;
- ownership of the event value supplied to an evaluation call.

A filter result is not an authorization decision. A caller must not use \`Accept(event) == true\` as proof that the publisher or consumer is trusted.

## 3. Public type and API contract

The public abstraction is a class template parameterized by the exact value type it evaluates:

\`\`\`cpp
namespace GPlatform::Events {

template<class T>
class EventFilter final {
public:
    using Predicate = std::function<bool(const T&)>;

    void Set(Predicate predicate);
    void Clear() noexcept;
    bool Accept(const T& event) const;

private:
    Predicate predicate_;
};

} // namespace GPlatform::Events
\`\`\`

The declarations above describe the intended public shape. The source header remains authoritative for exact declarations and compatibility requirements.

### 3.1 Template parameter

\`T\` is the value type evaluated by the predicate. It is not implicitly decayed, converted, or inferred at evaluation time. A filter instantiated as \`EventFilter<MyEvent>\` evaluates \`const MyEvent&\`.

The filter should be instantiated with the payload type that the caller intends to inspect. It should not use \`void*\`, untyped byte buffers, stringified type names, or a generic base class as a substitute for the actual event type when a typed payload is available.

If an application needs to inspect both payload and metadata, it should define a deliberate predicate input type or capture the required immutable policy/context in the callable. It must not silently reinterpret a payload as an \`Event<T>\` envelope.

### 3.2 Predicate

\`Predicate\` is a \`std::function<bool(const T&)>\`. It provides a stable standard-library callable boundary and permits ordinary functions, function objects, and compatible lambdas.

The callable receives a read-only reference. The filter must not copy, move, retain, or take ownership of the event value. The reference is valid only for the duration of the call to \`Accept\`; a predicate must not retain its address or a reference to it for later use.

A predicate should be deterministic for the same input and the same captured policy state. If it depends on mutable external state, time, randomness, I/O, or other changing inputs, that dependency must be explicit and its effect on repeatability must be documented by the owning application.

### 3.3 Set

\`Set(Predicate)\` replaces the currently configured predicate with the supplied callable.

Required semantics:

1. The new predicate becomes the filter's active predicate after a successful call.
2. A previous predicate is not composed implicitly with the replacement.
3. Repeated calls replace the prior callable; they do not append another condition.
4. Passing an empty \`Predicate\` is equivalent to clearing the filter and restores the neutral behavior.
5. The filter must not invoke the predicate as a side effect of installing it.
6. The operation must not retain references to caller-owned temporary objects except through the normal value/capture semantics of the supplied callable.

The callable's captures must have valid lifetimes. Capturing a local variable by reference is safe only when every possible evaluation is guaranteed to occur before that variable is destroyed.

### 3.4 Clear

\`Clear()\` removes the configured predicate.

After \`Clear()\`, the filter is in the same logical state as a newly constructed filter: it has no active predicate and accepts every value under the filter's neutral semantics.

The operation is intended to be idempotent. Calling it more than once must not produce an error or a different logical state.

\`Clear()\` is a configuration operation. It must not mutate any event, unregister a subscriber, cancel queued work, or change a route policy.

### 3.5 Accept

\`Accept(const T& event) const\` evaluates the active predicate against the supplied value.

Its result is defined as follows:

| Filter state | Required result |
|---|---|
| No predicate configured | \`true\` |
| Predicate returns \`true\` | \`true\` |
| Predicate returns \`false\` | \`false\` |
| Predicate throws | The exception propagates to the caller unless a separately documented higher-level boundary explicitly translates it. |

The empty-filter result is deliberately neutral: the absence of an optional filter must not accidentally reject all events. Applications that require deny-by-default behavior must express that policy explicitly and must not depend on an empty predicate to mean denial.

The method must not mutate the supplied event, change the configured predicate, or retain the event reference. It must not perform hidden retries or invoke the predicate more than once for a single call.

## 4. Evaluation semantics and composition

A filter represents one predicate. It does not implicitly implement a policy language or a rule engine.

When an application needs multiple conditions, it should compose them explicitly in one predicate or use a separately specified composition abstraction. The composition order, short-circuit behavior, exception behavior, and ownership of each constituent condition must be visible at the call site or in the dedicated composition contract.

For a manually composed conjunction, normal C++ short-circuit semantics apply:

\`\`\`cpp
filter.Set([&policy](const MyEvent& event) {
    return policy.IsEnabled() &&
           event.value >= policy.minimumValue &&
           event.category == policy.category;
});
\`\`\`

The filter itself must not reorder conditions, deduplicate them, cache previous results, or assume that predicates are pure. It must not infer a match from event type names, schema names, or routing metadata unless the supplied predicate explicitly performs that check.

### 4.1 Filtering is not routing

Filtering and routing answer different questions:

- **Filtering:** does this value satisfy this caller-selected predicate?
- **Routing:** is this event type and context permitted by the active route policy?
- **Subscription matching:** does the event context satisfy the declared subscription scope?
- **Authorization:** is this principal permitted to perform or receive this operation?
- **Schema validation:** does the payload conform to its registered contract?

These decisions must remain separate and ordered according to the EventBus security and delivery pipeline. A filter may narrow already eligible work; it must not bypass or replace any mandatory policy stage.

### 4.2 Filtering is not schema validation

A predicate can express an application-specific selection rule, but it is not a substitute for \`EventSchema<T>::Validate\`, descriptor validation, payload-size checks, or schema-registry compatibility checks.

A value rejected by schema validation must not be made acceptable merely because a filter returns \`true\`.

### 4.3 Filtering is not event transformation

The predicate receives \`const T&\` and returns only a boolean. It must not be used as a hidden transformation stage. If an application needs to normalize, enrich, redact, or replace event data, that operation belongs to an explicitly modeled transformation or middleware contract with its own ownership, ordering, and failure semantics.

## 5. Exception and failure contract

The filter must not silently convert a predicate exception into \`true\`. Doing so would turn an evaluation failure into acceptance and could widen the set of work that proceeds.

The filter's low-level contract is to allow the predicate exception to propagate. The caller that owns the larger operation must decide how to translate that exception into its result, diagnostic, retry, or rejection policy.

A caller integrating a filter into an EventBus publication or delivery path should:

1. identify the precise pipeline boundary at which the filter executes;
2. catch exceptions at that boundary;
3. report a deterministic failure outcome;
4. avoid treating an evaluation exception as a successful match;
5. preserve the distinction between a normal non-match and a failed evaluation;
6. ensure one filter failure cannot bypass mandatory routing or authorization checks.

A normal \`false\` result is not an exception and should not be reported as an infrastructure failure. It means only that the predicate did not select the value.

The filter should not log exceptions itself. Logging and diagnostic ownership belong to the caller, which has the operation context needed to avoid duplicate or sensitive logging.

## 6. State, lifetime, and concurrency

### 6.1 State ownership

The filter owns its \`std::function\` object by value. It does not own arbitrary objects referenced by captures inside that callable. The caller is responsible for capture lifetime and synchronization of any shared state used by the predicate.

A filter should normally be configured before it is published to concurrent readers. A configured filter can then be treated as read-only for the duration of the evaluation phase.

### 6.2 Thread-safety boundary

The filter must not claim implicit thread safety merely because \`Accept\` is a \`const\` member function.

Concurrent calls to \`Accept\` are safe only when:
- no thread concurrently calls \`Set\` or \`Clear\` on the same filter object; and
- the stored callable and every object it accesses support the actual concurrent invocation pattern.

Concurrent configuration and evaluation require external synchronization or a future explicitly designed snapshot-based implementation. A plain \`std::function\` member is not, by itself, a synchronization mechanism.

If a future implementation adds internal synchronization or immutable predicate snapshots, it must specify the visibility point for replacement, the lifetime of in-flight callable snapshots, and the cost of evaluation. It must not introduce a hidden lock into a latency-sensitive hot path without measured justification.

### 6.3 Reentrancy

The filter should not hold an internal lock while invoking user-supplied predicate code. Predicate code is user code and may call other platform services, including code that indirectly consults the same filter. Any future synchronization design must avoid deadlocks and must document reentrant behavior.

### 6.4 Copy and move behavior

Copying a filter, where supported, copies the callable according to \`std::function\` semantics. Moving a filter transfers its callable according to the standard-library type's move semantics. The API must not imply that copying a filter creates an independent copy of objects captured by reference or shared pointer.

If copy/move operations are restricted in a future revision, that is a public API compatibility change and must be justified explicitly.

## 7. Performance and resource discipline

The filter is intended for potentially frequent evaluation. Its implementation should remain small and predictable.

Requirements:

- No allocation is required by an ordinary \`Accept\` call beyond allocations or work performed internally by the user predicate.
- No event copy is required for evaluation.
- No hidden queue, thread, timer, cache, registry, or I/O is permitted.
- No result cache may be introduced unless its invalidation and predicate-purity contract are separately specified.
- Predicate installation may allocate as permitted by \`std::function\`; that cost belongs to configuration, not to the filter's per-event contract.
- The hot path should consist only of checking whether a predicate exists and, when present, invoking it once.
- The filter must not impose a global lock or shared global state on unrelated filter instances.

Performance claims must be supported by benchmarks on representative payloads and predicate shapes. The presence of \`std::function\` must not be described as allocation-free in every construction or replacement scenario.

## 8. Data safety and security

A filter is not a security control. It is an ordinary in-process predicate wrapper.

The following rules apply:

1. Do not use a filter as the only tenant, workspace, project, principal, or classification boundary.
2. Do not treat a positive filter result as evidence of authentication or authorization.
3. Do not expose restricted payload fields to a predicate whose owner is not permitted to inspect them.
4. Do not capture credentials, private keys, access tokens, or other secrets in long-lived predicates.
5. Do not allow a predicate to mutate shared event state through captured aliases.
6. Do not retain event references or pointers beyond the evaluation call.
7. Keep predicate execution bounded; avoid blocking I/O and unbounded computation in a dispatch-sensitive path.
8. If predicate logic depends on mutable policy, define how that policy is versioned, synchronized, and audited outside this class.

If a predicate evaluates sensitive metadata, the caller must enforce the appropriate data-classification and access-control contract before exposing that metadata to the predicate.

## 9. Integration guidance

### 9.1 Direct use

\`\`\`cpp
#include <GPlatform/Events/EventFilter.hpp>

#include <string>

struct AssetImported {
    std::string assetType;
    std::size_t byteCount = 0;
};

GPlatform::Events::EventFilter<AssetImported> filter;
filter.Set([](const AssetImported& event) {
    return event.assetType == "texture" && event.byteCount > 0;
});

const AssetImported event{"texture", 4096};
if (filter.Accept(event)) {
    // Continue with the caller-owned operation.
}
\`\`\`

The example demonstrates value selection only. It does not register a subscriber, publish an event, validate an event schema, or authorize access.

### 9.2 Resetting to neutral behavior

\`\`\`cpp
GPlatform::Events::EventFilter<AssetImported> filter;

const AssetImported event{"mesh", 128};
const bool acceptedWithoutPredicate = filter.Accept(event); // true

filter.Set([](const AssetImported& value) {
    return value.assetType == "texture";
});

filter.Clear();
const bool acceptedAfterClear = filter.Accept(event); // true
\`\`\`

### 9.3 Exception boundary at the integration point

\`\`\`cpp
try {
    if (filter.Accept(event)) {
        // Perform the operation owned by the caller.
    } else {
        // A normal filter non-match.
    }
} catch (const std::exception& error) {
    // Translate the evaluation failure at the owning operation boundary.
    // Do not treat it as an accepted event.
}
\`\`\`

The caller should also handle non-standard exceptions when its failure-containment contract requires it. The filter itself does not decide whether the larger operation should retry, reject, quarantine, or stop.

### 9.4 EventBus integration rule

If EventBus later exposes a first-class subscription filter, its integration must define:
- whether the filter is evaluated during subscription selection or at another explicit stage;
- whether it sees only the payload or a documented immutable envelope/context view;
- whether it runs before or after route and authorization checks;
- how exceptions are translated into \`EventResult\` and diagnostics;
- whether synchronous and asynchronous publication use identical selection semantics;
- whether a selected-recipient snapshot is captured at enqueue time;
- how replacement and removal interact with already admitted work;
- how predicate lifetime and concurrent reconfiguration are controlled.

Until such an integration contract exists, consumers must not assume that including \`EventFilter.hpp\` automatically changes \`Subscribe\`, \`Publish\`, routing, or dispatch behavior.

## 10. Compatibility and API evolution

The public template name, namespace, predicate input type, and meaning of the three core operations form the compatibility surface.

Changes that require explicit compatibility review include:

- changing the neutral empty-filter result;
- changing \`Accept\` from exception propagation to exception swallowing or vice versa;
- changing \`Predicate\` to accept a mutable reference or a different event representation;
- making evaluation implicitly asynchronous;
- adding hidden global state or mandatory EventBus dependencies;
- changing copy/move behavior;
- adding synchronization with different visibility or latency semantics;
- making a filter mutate or retain the evaluated event.

New functionality should be additive and should not silently redefine the meaning of existing calls. Any API expansion must preserve the distinction between filtering, routing, authorization, validation, and delivery.

## 11. Required verification strategy

The EventFilter contract should be covered by a dedicated focused test target or a clearly named test section in the EventBus test suite. Tests must validate externally observable semantics rather than private implementation details.

### 11.1 Functional tests

| Test case | Required assertion |
|---|---|
| Default construction | \`Accept\` returns \`true\` when no predicate exists. |
| Matching predicate | A value satisfying the predicate is accepted. |
| Non-matching predicate | A value not satisfying the predicate is rejected. |
| Predicate replacement | The most recently installed predicate is the one evaluated. |
| Clear | Clearing restores neutral acceptance. |
| Empty predicate | Installing an empty \`Predicate\` has the same logical result as clearing. |
| Single evaluation | One call to \`Accept\` invokes the configured predicate exactly once. |
| Read-only input | Predicate receives \`const T&\` and cannot mutate the value through the filter API. |
| Exception propagation | A thrown exception is observable by the caller and is not converted to acceptance. |
| Independent instances | Configuring one filter does not affect another filter. |
| Copy/move semantics | Supported value operations preserve the documented callable semantics. |

### 11.2 Lifetime and concurrency tests

Where the implementation and supported usage require them, verify:

- captured values remain valid for the complete evaluation lifetime;
- a predicate is not invoked after its owning filter has been destroyed;
- concurrent read-only evaluations work when the predicate itself is safe for concurrent invocation;
- callers do not concurrently mutate configuration without the required external synchronization;
- reentrant predicate behavior does not deadlock;
- no event reference is retained after \`Accept\` returns.

Thread-sanitizer coverage is appropriate for supported concurrent-read scenarios and any future synchronization implementation. Tests must not assert thread safety for concurrent \`Set\`/\`Clear\` and \`Accept\` unless that guarantee has first been added to the public contract and implementation.

### 11.3 Integration tests

If EventBus adopts the filter as a subscription or dispatch feature, integration tests must additionally prove that:
- route denial and authorization denial cannot be overridden by a positive filter result;
- schema-invalid events do not become valid through filtering;
- a normal non-match is distinguishable from predicate failure;
- a predicate exception follows the documented failure path;
- synchronous and asynchronous paths apply equivalent filter semantics;
- already admitted asynchronous work follows the documented recipient-snapshot rule;
- filter replacement does not unexpectedly redirect already accepted work;
- filtering does not bypass overload, lifecycle, or shutdown guarantees.

### 11.4 Build and packaging verification

The header is part of the public include directory installed by the EventBus CMake target. Verification should include:

- compiling a translation unit that includes \`<GPlatform/Events/EventFilter.hpp>\` directly;
- compiling a translation unit that includes \`<GPlatform/Events/Events.hpp>\`;
- confirming the owning target publishes the required include directory and C++ standard;
- confirming an installed-package consumer can include the header through the exported EventBus target;
- checking that the public header does not depend on private \`detail/\` headers.

Tests and benchmarks must be run through the repository's approved manual process. Documentation work must not trigger GitHub Actions or any other workflow.

## 12. Include and build contract

Direct inclusion is:

\`\`\`cpp
#include <GPlatform/Events/EventFilter.hpp>
\`\`\`

The umbrella include is:

\`\`\`cpp
#include <GPlatform/Events/Events.hpp>
\`\`\`

The owning build product is the Level 1 EventBus library. Consumers should link the exported EventBus target rather than manually reconstructing its include paths or dependencies:

\`\`\`cmake
find_package(GPlatformEvents CONFIG REQUIRED)

target_link_libraries(MyTarget
    PRIVATE
        GPlatform::Events
)
\`\`\`

The EventBus CMake installation exports the public \`include/GPlatform/Events\` directory. The filter is a public header-level abstraction; it must not require a separate runtime library or a second owner target.

## 13. Design invariants

The following invariants govern all implementations and integrations:

1. A filter evaluates exactly one typed value per \`Accept\` call.
2. The predicate receives the value as \`const T&\`.
3. No configured predicate means neutral acceptance.
4. \`Set\` replaces; it does not compose.
5. \`Clear\` restores the neutral state and is idempotent.
6. A predicate exception is never silently converted into acceptance.
7. The filter does not mutate or retain the evaluated event.
8. The filter does not own routing, authorization, schema validation, subscription lifecycle, or delivery.
9. A filter can narrow caller-selected work but cannot grant permission denied by another policy.
10. Concurrency guarantees must be explicit; \`const\` alone is not a thread-safety guarantee.
11. Evaluation must remain synchronous and free of hidden infrastructure side effects.
12. Any integration into EventBus must preserve the same observable contract for every supported publication mode.

## 14. Maintenance rule

Changes to \`EventFilter.hpp\` must update this contract in the same change whenever they affect public declarations, neutral behavior, exception semantics, lifetime, concurrency, or integration guarantees.

The implementation, focused tests, public umbrella include, installed-package behavior, and this document must describe one coherent API. Do not document a capability as implemented merely because it is desirable. Conversely, do not weaken the target contract to normalize an accidental implementation limitation.

The source header defines what a compiler sees; this document defines the intended engineering behavior and the boundaries that maintainers must preserve.
