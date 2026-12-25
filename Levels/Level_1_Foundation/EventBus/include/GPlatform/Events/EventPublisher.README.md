# EventPublisher — Normative API Contract

## 1. Purpose

`EventPublisher<T>` defines the smallest polymorphic contract for publishing values of one event type into an event-delivery boundary.

Its purpose is to let a producer depend on a publication capability rather than on a concrete transport, dispatcher, queue, storage engine, or subscriber registry. A component that only needs to publish an event should be able to receive an `EventPublisher<T>&` (or another explicitly lifetime-managed reference to it) without learning how the event is routed or delivered.

This header is a public contract in Level 1 Foundation. It must remain small, stable, transport-neutral, and usable by independent producers and adapters.

The publisher contract is not itself an EventBus implementation. It does not own subscriptions, dispatch workers, queues, routing policies, middleware, schema registries, journals, outboxes, checkpoints, network connections, or shutdown coordination.

## 2. Canonical responsibility and ownership

The publisher contract owns only:

- The event type parameter `T` that identifies the values accepted by this publisher.
- The polymorphic publication operation.
- The result type returned by that operation.
- A virtual destructor that permits safe destruction through a base-class pointer.

The concrete implementation owns the actual publication behavior and all resources required to provide it.

The producer owns the event value it passes to `Publish`. The publisher borrows that value for the duration of the call. The publisher must not retain the address or reference after the call returns. An implementation that queues or otherwise defers work must create or acquire its own safe value ownership before returning.

The publisher interface does not transfer ownership of the publisher object. Its lifetime must be governed by the component that constructs and owns the concrete implementation. Consumers must not retain a reference beyond that owner's documented lifetime.

## 3. Public API shape

The public contract is:

```cpp
#pragma once

#include "EventResult.hpp"

namespace GPlatform::Events
{
    template<class T>
    class EventPublisher
    {
    public:
        virtual ~EventPublisher() = default;

        virtual EventResult Publish(const T& event) = 0;
    };
}
```

The declaration above expresses the intended minimal surface. The header should not acquire unrelated dependencies or expose implementation-specific types.

### 3.1 Template parameter

- `T` is the concrete event value type accepted by this publisher.
- One `EventPublisher<T>` instance publishes one event type. A multi-type producer should depend on multiple typed publisher interfaces or on a separate higher-level abstraction with an explicit contract.
- The event is passed as `const T&` to avoid an unconditional copy at the interface boundary and to prevent the publisher from modifying the producer's object.
- Event values must be valid object types with a usable lifetime for the duration of the call. The concrete event schema and validation rules belong to the event contract and schema facilities, not to this interface.
- The publisher must not infer a stable wire identity from compiler-specific type names. Stable event names and schema versions belong to the registered event schema.

### 3.2 Virtual destructor

The destructor must remain public and virtual. This permits a concrete publisher to be destroyed safely through an `EventPublisher<T>*`.

The interface must not perform shutdown, flush, drain, or resource release in its destructor. Those operations belong to the concrete service's explicit lifecycle contract. Destruction of an interface reference must never be mistaken for a reliable delivery or persistence guarantee.

### 3.3 Publish operation

`Publish(const T& event)` is the single required operation.

Its contract must specify that:

1. The call attempts to submit the supplied event to the concrete publisher's publication boundary.
2. The input value is observed as immutable through this interface.
3. The input reference is borrowed only for the duration of the call.
4. The returned `EventResult` describes the outcome known to the implementation at the time it returns.
5. The operation does not imply durable persistence, remote acknowledgement, or successful processing by every consumer.
6. Any asynchronous behavior must be explicitly documented by the concrete implementation. The name `Publish` alone does not promise asynchronous execution.
7. A concrete implementation must document its thread-safety and reentrancy guarantees. The base interface must not silently promise that every implementation is safe for concurrent calls.
8. Failure must be observable through the returned result. A publisher must not silently convert rejection, queue saturation, validation failure, authorization failure, or stopped state into success.

The method is intentionally not declared `noexcept`: the base contract does not claim that every concrete implementation can guarantee non-throwing behavior under allocation failure or other exceptional runtime conditions. Implementations should use `EventResult` for expected operational failures and document any exceptional conditions that may still escape.

## 4. EventResult semantics

The return value is `EventResult`, defined by `EventResult.hpp`. It carries:

- `status`: the classified outcome.
- `delivered`: the number of consumers reported as delivered to by the operation.
- `message`: human-readable diagnostic context. It must not contain secrets or sensitive payload data.
- `sequence`: the sequence associated with the publication when one is available.

The publisher contract must preserve the distinction between acceptance and delivery.

### 4.1 Accepted outcomes

The current `EventResult::Accepted()` predicate treats these statuses as accepted:

| Status | Contract interpretation |
|---|---|
| `Delivered` | The implementation reports successful delivery to the applicable consumer set. |
| `Accepted` | The publication boundary accepted the event; this is not proof of consumer processing. |
| `AcceptedQueued` | The event was accepted into an asynchronous queue; processing may still be pending. |
| `Stored` | The event was persisted by a durable publication path; this is not proof of remote processing. |
| `NoSubscribers` | The publication was valid, but no eligible subscriber received it. |

An accepted result must never be interpreted as a universal guarantee that every intended consumer has completed its work.

### 4.2 Failure outcomes

The result model also distinguishes rejection and operational failure, including queue saturation, queue timeout, stopped service, validation failure, schema incompatibility, middleware rejection, listener failure, authorization denial, storage failure, cancellation, transport failure, and consumer overload.

A publisher implementation must preserve the most accurate available status. It must not replace a specific failure with a generic success result.

### 4.3 No false exactly-once promise

The interface does not define delivery guarantees. It must not claim at-most-once, at-least-once, effectively-once, or exactly-once behavior unless the concrete implementation documents the scope and mechanism that establish that guarantee.

Durable storage, retry, deduplication, acknowledgement, and recovery are separate capabilities. They must be exposed through explicit contracts rather than inferred from this base interface.

## 5. Synchronous and asynchronous behavior

The signature accepts a borrowed `const T&` and returns an `EventResult`. It does not carry a completion callback, future, cancellation token, deadline, delivery policy, or explicit execution mode.

Therefore:

- A synchronous implementation may complete its dispatch attempt before returning.
- An implementation may accept work for later processing only if it first establishes ownership of the event value and returns a status that accurately communicates queue acceptance.
- A queued result means accepted for later work, not delivered.
- The interface does not provide a way to await later completion. A caller requiring completion observation must use a richer API supplied by the concrete service or a separate receipt/completion contract.
- A caller requiring cancellation must use an explicit cancellation-capable API. It must not assume that dropping a publisher reference cancels accepted work.

Implementations must not block indefinitely without documenting that behavior and its relationship to queue capacity, timeouts, and shutdown.

## 6. Relationship to EventBus

The EventBus is the concrete event infrastructure. Its broader API includes typed publication, asynchronous publication, subscriptions, routing, schema validation, middleware, lifecycle control, diagnostics, and durable or distributed workflows.

`EventPublisher<T>` must not duplicate those responsibilities.

An adapter may implement `EventPublisher<T>` and forward a typed event to a suitable EventBus publication path. Such an adapter must:

- Keep the EventBus as the owner of dispatch, subscription, routing, and lifecycle state.
- Preserve the EventBus result without weakening its status semantics.
- Define how the adapter supplies event context and producer identity when the minimal publisher method does not accept them.
- Define whether the adapter uses local synchronous publication or another explicitly selected path.
- Avoid creating a second queue, subscriber registry, history store, or lifecycle manager.
- Ensure the referenced EventBus outlives the adapter and every call made through it.
- Document concurrency and shutdown behavior.

The existence of this interface does not, by itself, mean that the EventBus derives from it or that an adapter is already registered. Such integration must be established by actual implementation and tests, not inferred from a header include or a type name.

## 7. What must not be added to this header

Keep the base contract deliberately narrow. The following do not belong in `EventPublisher.hpp`:

- Subscriber registration, unregistration, pause, or resume.
- Event routing rules, channel filters, tenant policies, or authorization engines.
- Event queues, worker pools, scheduling, retries, or backpressure implementation.
- Event history, metrics, tracing, audit, journal, outbox, dead-letter, or checkpoint storage.
- Serialization formats, network frames, TCP details, encryption providers, or peer state.
- Event schema registration or schema migration logic.
- EventBus construction, configuration, start, stop, drain, or shutdown methods.
- Global singleton access, hidden service locators, or global mutable state.
- Concrete transport or storage dependencies.
- Convenience overloads that obscure the distinction between acceptance and delivery.

If a new capability is required, introduce or extend the contract that owns that capability. Do not turn this interface into a second EventBus facade.

## 8. Error, diagnostics, and security requirements

- Expected publication failures should be returned as specific `EventStatus` values.
- Diagnostic messages should explain the failure category without embedding event payloads, credentials, cryptographic material, or confidential metadata.
- The interface must not log event data itself. Logging and audit policy belong to the implementation and the platform diagnostics facilities.
- Authentication and authorization are responsibilities of the concrete publication boundary. A publisher must not claim that a producer is authorized merely because it holds an interface reference.
- Confidential and restricted event handling must follow the registered schema and access-control policy of the underlying service.
- A publisher must not mutate the event value to inject metadata. If context must be added, the adapter or concrete service should construct the appropriate publication context separately.
- Error text is diagnostic, not a stable machine-readable API. Callers must branch on `EventStatus`, not parse `message`.

## 9. Thread safety and reentrancy contract

The abstract base class contains no state and introduces no synchronization.

Each concrete implementation must document:

- Whether multiple threads may call `Publish` concurrently.
- Whether calls for the same event type are serialized.
- Whether callbacks can execute inline on the publishing thread.
- Whether a callback can publish another event recursively.
- Whether publication is permitted during shutdown or drain.
- What happens when a publisher is called after its backing service has stopped.
- Whether the implementation applies bounded queue capacity and producer backpressure.

The implementation must not hold internal registry or queue locks while invoking arbitrary user callbacks. It must avoid lock-order inversions and must define a safe reentrancy policy.

## 10. Ownership and lifetime rules

- The caller retains ownership of the input event.
- The publisher may inspect the event only while the call is active unless it has made an independent safe copy or acquired an explicit shared immutable ownership mechanism.
- A deferred task must never capture a reference to the caller's stack object.
- The publisher object must outlive each active call.
- Any backing EventBus, executor, queue, or service must outlive the adapter that uses it.
- Destruction of the abstract interface is not a substitute for explicit service shutdown or queue draining.

These rules are mandatory for avoiding dangling references, use-after-free, and ambiguous shutdown behavior.

## 11. Compatibility and evolution

This is a public C++ interface. Changes to its template shape, virtual function set, parameter types, return type, namespace, or destructor contract can affect source compatibility and ABI.

Evolution rules:

1. Preserve the namespace `GPlatform::Events`.
2. Preserve the typed publisher model unless a deliberate versioned API migration is approved.
3. Do not add virtual methods casually. Adding a virtual member changes the polymorphic contract and may break ABI compatibility.
4. Prefer a separate capability interface for asynchronous completion, durable receipts, cancellation, or metadata-rich publication.
5. Keep the header self-contained: including it must provide the declaration and all types required by that declaration.
6. Do not rely on transitive includes from unrelated umbrella headers.
7. Keep the interface independent of platform-specific headers and optional transport dependencies.
8. Any breaking change must include migration guidance and compatibility tests.

## 12. Required verification

The contract is not adequately verified by checking that the header compiles in the EventBus target. Verification must cover the public interface independently.

### 12.1 Compile-time contract tests

Tests should establish that:

- `EventPublisher<T>` is an abstract class.
- It has a public virtual destructor.
- It is polymorphic.
- It cannot be instantiated directly.
- Its publication operation has the expected parameter and return types.
- A concrete implementation can be used through an `EventPublisher<T>&` or pointer.
- A concrete implementation is safely destructible through the base pointer.
- The header compiles when included on its own, without relying on `Events.hpp` or another umbrella header.

### 12.2 Behavioral contract tests

A small fake publisher should verify that:

- The exact event value is passed to the implementation.
- The publisher does not modify the caller's event through the const-reference contract.
- The exact `EventResult` returned by the implementation reaches the caller unchanged.
- Accepted and failed statuses remain distinguishable.
- A deferred implementation owns its event value after the call returns.
- A failed publication does not masquerade as successful delivery.
- Destruction through the base interface invokes the concrete destructor.

### 12.3 Adapter integration tests

If an EventBus adapter is provided, integration tests should verify:

- A publication through the interface reaches the intended EventBus path.
- The EventBus result status, delivered count, message, and sequence are preserved.
- No-subscriber, validation, authorization, queue-full, stopped, and listener-failure outcomes remain observable.
- The adapter does not own or duplicate EventBus subscriptions or lifecycle state.
- Concurrent calls follow the adapter's documented thread-safety contract.
- The adapter does not retain the caller's event reference after returning.
- Calls made after backing-service shutdown return a defined failure rather than accessing destroyed state.

### 12.4 Build and packaging tests

- Compile the header in isolation using the repository's supported C++20 toolchain.
- Compile a separate consumer that includes only `GPlatform/Events/EventPublisher.hpp`.
- Verify the installed include path and package export expose the header.
- Verify no private source-tree path or implementation-only dependency leaks into the public interface.
- Run the relevant unit and integration tests under the supported sanitizer profiles where available.

## 13. Recommended consumer pattern

A producer that only needs the publication capability should depend on the narrow interface:

```cpp
#include <GPlatform/Events/EventPublisher.hpp>

struct AssetImported
{
    unsigned assetCount = 0;
};

class AssetImportReporter
{
public:
    explicit AssetImportReporter(
        GPlatform::Events::EventPublisher<AssetImported>& publisher)
        : publisher_(publisher)
    {
    }

    GPlatform::Events::EventResult Report(unsigned count)
    {
        const AssetImported event{count};
        return publisher_.Publish(event);
    }

private:
    GPlatform::Events::EventPublisher<AssetImported>& publisher_;
};
```

The referenced publisher must outlive `AssetImportReporter`. If that lifetime cannot be guaranteed structurally, the owning composition layer must provide an explicit lifetime-managed handle. The example deliberately does not construct a global EventBus or hide ownership behind a singleton.

## 14. Definition of done

`EventPublisher.hpp` is ready for production use when all of the following are true:

- Its public surface is minimal, self-contained, and transport-neutral.
- Its ownership, borrowing, lifetime, and polymorphic destruction rules are unambiguous.
- The meaning of `EventResult` is preserved without conflating acceptance and delivery.
- Synchronous and deferred behavior are not confused.
- Thread safety and reentrancy are documented by each concrete implementation.
- No EventBus implementation responsibilities have leaked into the publisher interface.
- Standalone compile-time and behavioral contract tests pass.
- Any concrete EventBus adapter has independent integration and lifetime tests.
- The installed package exposes the header correctly.
- Compatibility changes are versioned and accompanied by migration guidance.

**Architectural rule:** depend on `EventPublisher<T>` when a component needs only the ability to publish one event type. Depend on the richer EventBus contract only when the component genuinely needs EventBus-specific capabilities. This keeps producers decoupled while preserving one authoritative owner for event delivery.
