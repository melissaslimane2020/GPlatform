# EventError.hpp — Event Failure and Validation Exception Contract

> **Document type:** Normative design and public API contract  
> **Owning system:** Level 1 — Foundation / EventBus  
> **Canonical header:** `include/GPlatform/Events/EventError.hpp`  
> **Canonical namespace:** `GPlatform::Events`  
> **Language baseline:** C++20  
> **Public dependency:** C++ standard library only (`<stdexcept>`)  
> **Status:** Defines the intended contract and documents the current public declarations. It does not claim that every recommended policy or diagnostic facility is already implemented.

## 1. Purpose

`EventError.hpp` defines the exception boundary for failures that are specifically attributable to the EventBus domain. It gives callers one stable type to catch when they want to handle EventBus exceptions, while allowing callers that need to distinguish invalid event input to catch a more specific subtype.

The header is deliberately small. It is a public vocabulary and type-identity contract, not an event dispatcher, validation engine, result container, retry policy, logging facility, or transport implementation.

The public hierarchy is:

```text
std::exception
  └── std::runtime_error
        └── GPlatform::Events::EventError
              └── GPlatform::Events::EventValidationError
```

The declarations currently provided are equivalent to:

```cpp
#pragma once

#include <stdexcept>

namespace GPlatform::Events {

class EventError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class EventValidationError : public EventError {
public:
    using EventError::EventError;
};

} // namespace GPlatform::Events
```

This hierarchy is the stable starting point for EventBus-specific exception handling. Any future expansion must preserve its substitutability and must not silently change the meaning of either existing type.

## 2. Architectural ownership and boundaries

EventBus, within Level 1 Foundation, owns these exception types because they describe failures at the event infrastructure boundary.

The ownership rules are:

- EventBus owns the meaning of `EventError` and `EventValidationError`.
- Event producers own the semantic meaning and domain validity of their payloads.
- The event schema and context contracts own their respective structural and metadata validation rules.
- Dispatch, routing, persistence, retry, transport, and security components own the operational decisions they make when a failure occurs.
- Higher-level systems may catch these exceptions, translate them into their own domain-level result or diagnostic, and preserve the original cause where their API permits it. They must not redefine or shadow the EventBus exception types.
- The exception hierarchy must not depend on UI, project-management, rendering, audio, platform-window, database, or network implementation headers.

The public header must remain usable by a consumer that only needs to identify or catch an EventBus exception. Including it must not initialize the bus, allocate infrastructure resources, register handlers, open storage, or establish network connections.

## 3. Meaning of the public types

### 3.1 `EventError`

`EventError` is the common base for exceptions whose origin belongs to the EventBus subsystem.

It provides:

- A stable catch boundary for EventBus-specific exceptions.
- Compatibility with standard C++ exception handling through `std::runtime_error`.
- A human-readable diagnostic message supplied at construction.
- Compatibility with existing code that catches `std::exception` or `std::runtime_error`.

It does not, by itself, classify a failure as transient, permanent, retryable, security-related, or safe to ignore. Those decisions require the operation's result, policy, and context.

### 3.2 `EventValidationError`

`EventValidationError` identifies an EventBus exception caused by invalid event input or a violated event contract.

Examples of validation concerns that may lead an owning component to report this category include:

- Missing or invalid event identity when identity is required.
- Invalid event-context metadata or values outside declared bounds.
- An invalid schema descriptor or incompatible schema version.
- A payload that fails its registered schema validator.
- A violation of a documented event admission constraint.
- Invalid metadata required by the selected routing or delivery contract.

The precise validation rule belongs to the component that owns that rule. This exception type does not perform validation and does not imply that every validation failure in every GPlatform domain must be represented by this class.

A validation failure is normally a deterministic input or contract problem. It should not be blindly retried without changing the invalid input, schema, or policy.

## 4. Inheritance and substitutability contract

The inheritance relationship is intentional:

- Every `EventValidationError` is an `EventError`.
- Every `EventError` is a `std::runtime_error`.
- Code catching `EventError` must also handle `EventValidationError`.
- Code requiring special validation handling may catch `EventValidationError` before catching `EventError`.
- Existing callers that catch `std::exception` remain able to handle both types.

The classes must remain publicly and unambiguously derived from their stated bases. They must not introduce multiple inheritance from unrelated exception roots, because that would complicate catch behavior and exception identity.

The inherited constructors preserve the standard runtime-error message construction interface. The header must not add a constructor that silently discards, rewrites, or ambiguously interprets the supplied message.

## 5. Construction and diagnostic message contract

The current classes inherit their constructors. Consequently, callers may construct them using the message forms supported by `std::runtime_error`, for example a C string or a `std::string`.

```cpp
#include <GPlatform/Events/EventError.hpp>

using namespace GPlatform::Events;

throw EventError("EventBus is not accepting new events");

throw EventValidationError("Event context is invalid");
```

Messages must be:

- Clear, concise, and specific to the failed operation or violated contract.
- Safe to expose to the intended diagnostic audience.
- Free of credentials, access tokens, encryption keys, secret payloads, and unnecessary personal data.
- Useful without requiring the reader to inspect private implementation state.
- Stable enough for human diagnosis, but not treated as a machine-readable error identifier.

Callers must not parse `what()` text to determine program control flow. Message wording may improve over time; type identity and documented result/status contracts are the appropriate programmatic mechanisms.

The lifetime of the pointer returned by `what()` follows the standard exception contract: callers must not retain it beyond the lifetime of the exception object. If a message must outlive the exception, copy it into an owned string while the exception is alive.

## 6. Exceptions are not EventResult

EventBus exposes a result-oriented failure vocabulary separately from this exception hierarchy. The public `EventResult` contract carries an `EventStatus`, a delivered count, a message, and a sequence value. Its status set includes outcomes such as `ValidationFailed`, `SchemaIncompatible`, `ListenerFailed`, `Unauthorized`, `StorageFailed`, `Cancelled`, and `TransportFailed`.

These mechanisms serve different purposes:

| Mechanism | Intended role |
|---|---|
| `EventError` | Common exception identity for EventBus-originated exceptional failures. |
| `EventValidationError` | More specific exception identity for invalid event input or contract violations. |
| `EventResult` | Explicit outcome returned by an operation that reports success or failure as data. |
| `EventStatus` | Machine-readable classification of an operation result. |
| Diagnostics / logs | Operational evidence, context, and investigation data. |

The existence of an exception type does not require every failed operation to throw. An API that promises an `EventResult` should report its documented outcome through that result rather than unexpectedly throwing for an ordinary, anticipated rejection.

Conversely, an exception-based API must not silently convert an exceptional failure into a success-shaped result.

A single failure should not be reported as both a successful delivery and an exception. If an operation has already committed an irreversible or durable step, its failure semantics must preserve that fact. For example, failure in a later notification stage must not be described as if a previously stored event had never been stored.

## 7. Choosing between an exception and a result

The owning API contract determines the failure channel.

Use an explicit result when:

- Rejection is an expected outcome of normal operation.
- The caller is expected to branch on a documented status.
- The operation participates in a retry, queue, delivery, or cancellation state machine.
- The failure must be aggregated across multiple consumers or delivery attempts.

Use an exception when:

- The called API explicitly documents exception-based failure.
- A required precondition is violated at an API boundary that uses exceptions.
- An exceptional infrastructure or programming failure cannot be represented by the documented return contract.
- Construction or another standard C++ operation throws and the API does not promise to absorb that exception.

Do not throw merely to avoid defining an ordinary result status. Do not return a generic failure result merely to suppress an exception that the API contract says must propagate.

## 8. Catching and handling

Catch the most specific type first:

```cpp
try {
    // Invoke an API whose contract permits EventBus exceptions.
} catch (const EventValidationError& error) {
    // Correct or reject the invalid event input.
    // Do not retry unchanged input.
} catch (const EventError& error) {
    // Handle another EventBus-specific exceptional failure.
} catch (const std::exception& error) {
    // Handle another standard-library or application exception.
}
```

Handling rules:

1. Catch by `const` reference to avoid slicing and unnecessary copies.
2. Catch `EventValidationError` before `EventError` when the distinction matters.
3. Catch `EventError` before broader standard exception types.
4. Do not catch and ignore an exception merely to keep the application running.
5. If a layer cannot resolve the failure, rethrow it or translate it at a documented boundary while retaining the original cause where possible.
6. Do not let exceptions escape a C ABI, operating-system callback boundary, or other boundary that forbids C++ exception propagation.
7. Do not assume an exception thrown by a listener has the same delivery semantics as an exception thrown by the publisher, storage layer, or transport layer.

A handler that catches an exception and continues must define what happens to the current event, the remaining listeners, acknowledgements, retries, and durable state. Those semantics belong to the dispatcher or delivery contract, not to this header.

## 9. Interaction with EventBus validation and delivery

The exception hierarchy is shared vocabulary across EventBus components, but it must not blur component ownership.

### Event context and schema

Context validation and schema validation are distinct checks. The component performing a check owns the relevant rule and diagnostic. If an exception-based API reports a context or schema contract violation, `EventValidationError` is the appropriate specialized category. An API returning `EventResult` may instead report the corresponding documented status.

### Dispatch and listeners

A listener failure is not automatically an invalid event. A valid event can trigger a listener that throws. The dispatcher must follow its own isolation and result policy, including whether other listeners continue to run. It must not relabel every listener exception as `EventValidationError`.

### Queues, retries, and persistence

Queue saturation, timeout, stopped lifecycle, storage failure, and retry exhaustion are operational outcomes. They must be classified by the owning operation's result or documented exception contract. They are not validation failures merely because they prevent delivery.

### Routing and security

An authorization rejection is not the same as malformed input. Security-sensitive details must not be placed in exception messages if doing so would disclose protected identities, policy internals, or payload data.

### Distributed transport

Remote failures must retain the distinction between local exception identity and remote protocol data. A C++ exception object, its dynamic type, and its `what()` pointer must never be serialized as a wire contract. A remote peer should communicate a versioned, bounded protocol error representation; the receiving process may translate that representation into its local result or exception vocabulary after validation.

## 10. Error taxonomy and future evolution

The two public types establish a deliberately small hierarchy. A future extension may add more specific EventBus exception categories only when all of the following are true:

- The category has a stable semantic distinction that callers genuinely need.
- The owning API has a documented reason to throw rather than return a result.
- The new type remains substitutable for `EventError`.
- Its relationship to existing `EventStatus` values is explicit.
- It does not duplicate a more suitable domain error type owned by another subsystem.
- Its diagnostic behavior, ABI implications, and compatibility policy are reviewed.
- Tests cover construction, catch ordering, propagation, and compatibility.

Do not create a class for every status value. A one-to-one exception hierarchy mirroring `EventStatus` would couple exception types to operational state-machine details and create unnecessary public API and ABI surface.

Do not add error codes, nested causes, source locations, retry hints, correlation fields, or serialization methods to these classes unless a separately reviewed public contract requires them. Such features need explicit ownership, compatibility, lifetime, and privacy rules. They must not be implied by this documentation.

## 11. ABI, API, and compatibility requirements

Because these types are public and derive from standard-library exception classes, changes to their layout, base classes, constructors, or exported visibility may affect binary compatibility.

The intended compatibility policy is:

- Preserve the namespace and public type names.
- Preserve the `EventError : std::runtime_error` relationship.
- Preserve the `EventValidationError : EventError` relationship.
- Preserve inherited message-construction behavior unless a deliberate breaking API revision is approved.
- Avoid adding data members to these public exception classes without an ABI review.
- Avoid inline global state, static registration, or hidden dependencies.
- Keep the header self-contained and directly includable.
- Keep implementation details out of the public interface.
- Document any deliberate source or binary compatibility break in the EventBus release notes and migration guidance.

The header currently requires only the standard `<stdexcept>` include. It should continue to avoid unnecessary project-specific includes.

## 12. Threading, lifetime, and ownership

The exception objects are ordinary C++ exception values. They do not own EventBus, listener, queue, project, or transport resources.

- Constructing or throwing an exception must not mutate EventBus global state.
- The exception object must be handled according to normal C++ exception lifetime rules.
- The message must remain valid for the lifetime of the exception object.
- Do not store references or pointers to temporary event payloads in the exception message or in future exception members.
- Do not share a mutable exception object between threads.
- If an exception is captured for deferred processing, preserve it using an owning mechanism such as `std::exception_ptr`, and rethrow it only in a context where C++ exception propagation is valid.
- Do not assume that catching an exception makes an asynchronous operation safe to continue; the owning component must still restore or preserve its invariants.

## 13. Security and privacy requirements

Exception messages are diagnostic data and may cross logging, UI, telemetry, crash-reporting, and support boundaries.

The design must therefore:

- Never include passwords, tokens, private keys, session secrets, or raw authentication material.
- Avoid embedding full event payloads by default.
- Avoid disclosing confidential tenant, project, workspace, or user data to unauthorized callers.
- Bound and sanitize externally supplied text before it reaches logs or user-facing diagnostics.
- Preserve the distinction between a public explanation and a privileged internal diagnostic.
- Avoid exposing remote peer internals or stack details across a trust boundary.
- Ensure that logging an exception does not recursively trigger another EventBus failure loop.

The exception type is not an authorization mechanism and does not make its message safe for every audience.

## 14. Performance and operational expectations

This header is a small type-definition header. It must have negligible compile-time and runtime impact beyond the standard exception dependency.

- No dynamic registration or static initialization.
- No hidden logging or telemetry in constructors or destructors.
- No allocation beyond the normal behavior of the inherited `std::runtime_error` construction.
- No dependency on the EventBus runtime being initialized.
- No attempt to use exceptions as the high-frequency success path.
- No swallowing of allocation or standard-library failures.

Exception construction is not a substitute for cheap status reporting in high-frequency event dispatch. APIs that are expected to reject events routinely should expose an explicit result contract.

## 15. Usage examples

### Throw a validation-specific exception

```cpp
#include <GPlatform/Events/EventError.hpp>

void RequireEventName(const std::string& name)
{
    if (name.empty()) {
        throw GPlatform::Events::EventValidationError(
            "Event type name must not be empty");
    }
}
```

This example demonstrates the exception type only. The actual EventBus schema and context validators remain owned by their respective APIs; consumers should not duplicate those validators.

### Catch the EventBus family

```cpp
try {
    PerformExceptionBasedEventOperation();
} catch (const GPlatform::Events::EventValidationError& error) {
    ReportInvalidEvent(error.what());
} catch (const GPlatform::Events::EventError& error) {
    ReportEventInfrastructureFailure(error.what());
}
```

### Keep result-oriented operations result-oriented

```cpp
const GPlatform::Events::EventResult result = bus.Publish(event);

if (!result) {
    // Inspect result.status and result.message according to the
    // EventResult contract. Do not assume this operation throws.
}
```

The example is illustrative: use the exact publish overload and event type supported by the consumer's selected EventBus API.

## 16. Required verification

The public contract should be protected by focused compile-time and runtime tests.

### Compile-time contract

Tests should verify:

- `EventError` derives publicly from `std::runtime_error`.
- `EventValidationError` derives publicly from `EventError`.
- Both types are catchable through their documented base types.
- The header can be included directly in a minimal translation unit.
- The public header does not require private implementation headers.

Example compile-time assertions:

```cpp
#include <GPlatform/Events/EventError.hpp>
#include <stdexcept>
#include <type_traits>

static_assert(std::is_base_of_v<std::runtime_error,
                                GPlatform::Events::EventError>);
static_assert(std::is_base_of_v<GPlatform::Events::EventError,
                                GPlatform::Events::EventValidationError>);
```

### Runtime contract

Tests should verify:

- Construction from a string literal.
- Construction from an owned `std::string`.
- The diagnostic returned by `what()` matches the supplied message while the exception is alive.
- `EventValidationError` is caught by a specific catch clause before the `EventError` clause.
- `EventError` catches both the base type and its validation subtype.
- Standard exception handling remains compatible.
- Exceptions are not sliced when propagated or rethrown.
- A documented exception-based API propagates the intended type.
- A result-based API reports its documented `EventStatus` rather than unexpectedly throwing for ordinary rejection.
- Listener, queue, storage, security, and transport failures are not incorrectly classified as validation failures.

Tests must assert observable contract behavior, not implementation line counts or exact diagnostic prose beyond the guarantees explicitly documented by the relevant API.

## 17. Acceptance criteria

The header and its surrounding EventBus contracts meet the intended standard when:

1. The two public types have one unambiguous owner and stable namespace.
2. The inheritance hierarchy and inherited constructors are preserved.
3. Callers can distinguish validation exceptions from other EventBus exceptions without parsing strings.
4. Expected operational outcomes use explicit result/status contracts where documented.
5. Exception propagation does not cross boundaries that prohibit it.
6. Listener isolation, retry, persistence, and acknowledgement semantics remain owned by their respective components.
7. Diagnostic messages are useful, bounded, and privacy-safe.
8. The public header remains self-contained and independent of EventBus runtime initialization.
9. Compile-time and runtime tests protect the hierarchy and handling behavior.
10. Public API and ABI changes follow the repository's compatibility and review policy.

## 18. Related contracts

- `EventResult.hpp` — explicit operation outcomes and `EventStatus`.
- `EventSchema.hpp` — schema identity, compatibility, and payload validation.
- `EventContext.hpp` — event metadata and context validation.
- `EventDispatcher.hpp` — listener invocation and listener-failure aggregation.
- `EventFailureHandler.hpp` — failure handling and dead-letter integration.
- `EventBus.hpp` — stable public EventBus facade.
- `EventBus/README.md` — system-level EventBus vision, guarantees, lifecycle, delivery, persistence, security, and integration boundaries.
- `Level_1_Foundation/README.md` — Foundation ownership and cross-system engineering principles.

---

**Normative reminder:** This document defines the intended contract of `EventError.hpp`. The header currently declares only `EventError` and `EventValidationError` with inherited `std::runtime_error` constructors. Result statuses, validation algorithms, diagnostics, retry decisions, persistence behavior, and transport handling remain the responsibility of their owning EventBus components.
