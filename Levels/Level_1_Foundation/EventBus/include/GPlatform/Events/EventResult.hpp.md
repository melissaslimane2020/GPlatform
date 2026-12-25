# EventResult.hpp Contract

## 1. Purpose and ownership

`EventResult.hpp` defines the public, value-based outcome contract for operations performed by GPlatform's Level 1 EventBus. It gives publishers, dispatchers, middleware, queues, durable-delivery paths, and consumers a common way to inspect the outcome of an event operation without requiring ordinary operational failures to be represented as C++ exceptions.

The contract has two public elements:

- `EventStatus`: a machine-readable classification of the operation's outcome.
- `EventResult`: the result value carrying that classification and the operation's delivery/accounting information.

The header belongs to `GPlatform::Events` and is part of the public include surface:

```cpp
#include <GPlatform/Events/EventResult.hpp>
```

The EventBus subsystem owns the meaning and evolution of these types. A caller may inspect and propagate a result, but must not redefine the semantics of a status locally.

## 2. Architectural position

`EventResult` is the common outcome vocabulary, not an event, an event payload, a delivery receipt, a durable record, or an exception.

Its role is deliberately narrow:

1. Describe what the operation has established at the boundary where the result is returned.
2. Distinguish completed delivery from admission, queueing, durable storage, rejection, and failure.
3. Report the number of listener deliveries that completed where the operation can measure it.
4. Carry a bounded human-readable diagnostic when useful.
5. Carry the relevant sequence value when the operation has one.

It does not itself publish events, invoke listeners, enqueue work, persist data, retry operations, authorize principals, validate schemas, or guarantee delivery. Those responsibilities remain with the EventBus components that own them.

A result describes the operation that produced it. It must not be interpreted as a universal statement about the eventual state of every downstream consumer or remote peer.

## 3. Public type contract

### 3.1 `EventStatus`

`EventStatus` is a scoped enumeration. Its values are:

| Status | Meaning and required interpretation |
|---|---|
| `Delivered` | The operation completed synchronous dispatch and at least one listener delivery was reported. It does not prove that a listener's external side effects are transactionally committed. |
| `Accepted` | The operation was accepted by the relevant EventBus boundary, but this value alone does not promise that asynchronous work has completed. The caller must use the API's documented completion mechanism when one exists. |
| `AcceptedQueued` | The asynchronous publication was admitted to the EventBus queue. It is an admission result, not a completion receipt. The later completion callback/result is authoritative for dispatch outcome. |
| `Stored` | The event was accepted by the relevant durable-storage boundary. Storage is not equivalent to remote delivery, consumer processing, or acknowledgement. |
| `NoSubscribers` | The operation completed normally but no matching subscriber received the event. This is a non-error outcome for the EventBus contract and is considered accepted by `Accepted()`. |
| `Rejected` | A policy or routing decision refused the operation. The caller must not treat the event as admitted. |
| `QueueFull` | The queue could not admit the event because its capacity/overflow policy prevented insertion. |
| `QueueTimeout` | Queue admission did not complete within the configured enqueue timeout. It is not evidence that delivery happened. |
| `Stopped` | The EventBus is stopping or no longer accepts the requested operation. |
| `ValidationFailed` | Event input, context, schema, serialization input, or another validation contract failed. Correct the cause before attempting the same operation again. |
| `SchemaIncompatible` | The event's schema/version is not compatible with the receiving or registered contract. This is distinct from generic malformed input. |
| `MiddlewareRejected` | Middleware deliberately rejected the operation. The middleware pipeline owns the rejection reason and policy. |
| `ListenerFailed` | At least one listener failed during dispatch. Other listeners may still have completed; inspect `delivered` and the operation's fan-out policy rather than assuming atomic rollback. |
| `Unauthorized` | Authentication or authorization policy did not permit the operation. Do not retry unchanged credentials or permissions as though this were a transient transport error. |
| `StorageFailed` | The required storage operation failed. Do not infer whether an earlier independent stage committed; consult the owning API's commit boundary. |
| `Cancelled` | The operation was cancelled according to its owning lifecycle or cancellation policy. Cancellation does not universally imply that no earlier side effect occurred. |
| `TransportFailed` | The relevant transport operation failed. This does not, by itself, prove that a remote peer did not receive the event; ambiguous network outcomes require idempotency/acknowledgement handling. |
| `ConsumerOverloaded` | One or more matching consumer scopes could not admit the delivery within their pending-delivery budget. Partial fan-out may have proceeded; inspect `delivered`. |

The enumeration is a classification vocabulary, not a retry policy. In particular, status values must not be grouped into a generic “retry all failures” branch. Retryability depends on the operation, its side effects, idempotency, persistence state, and the policy owned by the relevant component.

### 3.2 `EventResult`

The result is a small, copyable value with the following semantic fields:

| Field | Contract |
|---|---|
| `status` | The primary machine-readable outcome. This is the field callers should branch on. |
| `delivered` | Number of listener deliveries reported as completed by the producing operation. It may be non-zero for a partial-failure outcome. It is not a subscriber count, a remote acknowledgement count, or a durable-commit count. |
| `message` | Human-readable diagnostic context. It is not a stable machine-readable code and must not be parsed to drive control flow. It may be empty. |
| `sequence` | The relevant event sequence when assigned/available. Zero means that this result does not provide a sequence value; callers must not invent one or treat zero as a valid ordering position. |

The result is a snapshot of information available at the operation boundary. It is not a live view that updates as queued work proceeds.

## 4. Success and acceptance semantics

### 4.1 `Accepted()`

`Accepted()` answers one deliberately narrow question: did this operation reach an outcome that the EventBus contract classifies as accepted/non-error?

The accepted set is:

- `Delivered`
- `Accepted`
- `AcceptedQueued`
- `Stored`
- `NoSubscribers`

All other statuses are not accepted.

This classification must not be confused with “every subscriber completed successfully.” For example:

- `AcceptedQueued` means queue admission succeeded; dispatch may later fail.
- `Stored` means the storage boundary succeeded; it does not mean a remote peer acknowledged the event.
- `NoSubscribers` is accepted even though `delivered` is zero.
- A partial fan-out result such as `ConsumerOverloaded` is not accepted even if `delivered` is non-zero.

### 4.2 Explicit boolean conversion

The explicit `operator bool()` has exactly the same meaning as `Accepted()`. It exists for concise conditional use while preventing unintended implicit conversion in unrelated expressions.

Prefer explicit status inspection when different accepted outcomes require different follow-up behavior:

```cpp
const EventResult result = bus.Publish(event);

switch (result.status) {
case EventStatus::Delivered:
    // Synchronous dispatch completed.
    break;
case EventStatus::NoSubscribers:
    // The event was validly processed by the bus, but had no matching listener.
    break;
case EventStatus::AcceptedQueued:
    // Admission only. Await the documented completion signal.
    break;
case EventStatus::Stored:
    // Durable storage boundary completed; delivery is a separate concern.
    break;
default:
    // Handle rejection, partial failure, or operational failure.
    break;
}
```

A simple `if (result)` is appropriate only when all accepted statuses truly lead to the same caller behavior.

## 5. Construction and failure factory

A default-constructed result represents the default status `Delivered`, with zero deliveries, an empty message, and no sequence value. This default is suitable only where the surrounding operation intentionally defines that default as success. Code must not use default construction as a shortcut for “unknown” or “not yet completed.”

`EventResult::Failure(status, message)` is the standard convenience factory for constructing a failure-shaped result. It must preserve the supplied status and take ownership of the diagnostic message. The factory initializes the delivery count and sequence to zero; it does not infer retryability or attach hidden state.

Use it only with a status that is genuinely a non-accepted outcome. Do not pass `Delivered`, `Accepted`, `AcceptedQueued`, `Stored`, or `NoSubscribers` to a function named `Failure`, because doing so makes the code's intent contradictory.

Examples:

```cpp
return EventResult::Failure(
    EventStatus::ValidationFailed,
    "Event context does not satisfy the registered schema");

return EventResult::Failure(
    EventStatus::QueueTimeout,
    "Event queue admission timed out");
```

When a failure occurs after partial delivery, construct the result explicitly so the actual completed delivery count is retained. Do not use the convenience factory if its zero-delivery initialization would erase meaningful partial progress.

## 6. Delivery count and partial outcomes

The `delivered` field counts completed listener invocations reported by the operation. It does not make fan-out atomic.

The EventBus may continue dispatching to eligible listeners after another listener fails, subject to the dispatcher and subscription policies. Consequently, a result can legitimately have:

- `status == ListenerFailed` and `delivered > 0`;
- `status == ConsumerOverloaded` and `delivered > 0`;
- `status == NoSubscribers` and `delivered == 0`.

Callers must not discard `delivered` merely because `Accepted()` is false. It is important evidence when diagnosing partial fan-out and deciding whether compensating work, deduplication, or manual recovery is required.

The count does not prove that a listener committed a database transaction or completed an external side effect. If such a guarantee is required, it must be provided by an explicit transactional consumer/acknowledgement contract.

## 7. Queueing, persistence, and transport boundaries

The status must be interpreted at the boundary that produced it:

- Queue admission: `AcceptedQueued` confirms admission, not execution.
- Listener dispatch: `Delivered` and `ListenerFailed` describe local listener outcomes.
- Durable outbox append: `Stored` confirms the storage stage, not remote acknowledgement.
- Remote transport: `TransportFailed` describes a transport failure, which may leave delivery ambiguous.
- Consumer overload: `ConsumerOverloaded` describes admission pressure at consumer scope and may coexist with successful delivery to other scopes.

Never promote an earlier-stage result into a later-stage guarantee. For example, a queued result must not be logged as “delivered,” and a stored result must not be reported as “processed by all consumers.”

Where the API offers a completion callback, receipt, acknowledgement, checkpoint, or durable replay report, use that API for the later-stage fact it represents. Do not overload `EventResult` with the semantics of those separate contracts.

## 8. Sequence semantics

The sequence field is an optional piece of operation context, not a globally comparable timestamp and not a substitute for event identity.

- A non-zero sequence is meaningful only within the stream/partition and ordering contract that assigned it.
- A zero sequence means “not supplied by this result,” not “the first event.”
- Sequence values from unrelated streams, producers, tenants, partitions, or EventBus instances must not be compared unless their owning contract explicitly guarantees a common ordering domain.
- A sequence value does not prove successful listener processing or durable acknowledgement.
- Event identity and idempotency keys remain separate concepts.

Callers requiring replay or ordered processing must use the owning journal, outbox, checkpoint, or stream contract rather than infer guarantees from this field alone.

## 9. Diagnostics and privacy

`message` is for human diagnosis. It is not an error code, protocol field, localization key, or compatibility guarantee.

Requirements for producers of result messages:

- State the failed operation or violated contract clearly.
- Keep messages bounded and avoid untrusted unbounded input.
- Never include passwords, tokens, private keys, authentication material, or raw secret payloads.
- Avoid disclosing restricted tenant, project, workspace, or user information to an unauthorized caller.
- Do not expose stack traces, internal filesystem paths, or remote implementation details across trust boundaries.
- Preserve the machine-readable distinction in `status`; callers must not parse message text.

Messages may change between releases without changing the semantic identity of a status. If callers need structured details, the owning API must introduce a separately reviewed typed contract rather than encoding fields into message strings.

## 10. Exceptions versus result values

`EventResult` represents expected operation outcomes. It does not replace the EventBus exception hierarchy.

- Use a result status for documented outcomes such as validation rejection, queue saturation, authorization refusal, listener failure, or storage/transport failure when the called API promises a result.
- Use `EventError` / `EventValidationError` only where the invoked API explicitly documents exception-based failure.
- Do not unexpectedly throw for an ordinary rejection from a result-oriented API.
- Do not catch an exception and fabricate a successful `EventResult`.
- Do not serialize C++ exception objects or their `what()` pointers as distributed protocol data.

The API's documented failure channel takes precedence. A result-returning method should not require consumers to catch exceptions for routine statuses, while an exception-based method should not silently suppress exceptional failures.

## 11. Threading, lifetime, and ownership

`EventResult` owns its `std::string` message and scalar fields by value. It does not retain references to the event, payload, listeners, queue, EventBus, or storage backend.

- A result may be copied or moved as an ordinary value.
- A result returned for queued admission is a completed snapshot; later callback results are separate values.
- Concurrent mutation of the same result object requires caller-provided synchronization.
- The type does not provide atomic fields or implicit thread-safety for shared mutable access.
- The result must not contain borrowed pointers to temporary diagnostic or payload data.
- The type must remain independent of EventBus runtime initialization and global mutable state.

## 12. Serialization and distributed boundaries

The in-memory C++ representation of `EventResult` is not a wire format and must not be persisted by dumping its object bytes.

If a protocol needs to communicate an outcome remotely, the protocol owner must define a versioned representation with explicit field encoding, bounds, compatibility rules, and privacy policy. It must validate remote status values before mapping them to local `EventStatus` values.

Do not assume enum underlying values are stable protocol identifiers unless a separately versioned protocol explicitly freezes them. Do not transmit implementation-specific C++ layout, padding, `std::string` internals, or exception objects.

## 13. API, ABI, and evolution policy

Because this is a public header consumed by multiple GPlatform systems, changes must be reviewed as public API changes.

The intended rules are:

1. Preserve the namespace and public names unless a deliberate breaking revision is approved.
2. Preserve the meaning of existing statuses; never silently repurpose a value.
3. Add a new status only when callers need a stable semantic distinction that cannot be represented correctly by an existing value.
4. Document whether the new status is accepted by `Accepted()` and `operator bool()`.
5. Define partial-delivery, sequence, and retry implications for every new status.
6. Do not create one status for every low-level error string or internal implementation branch.
7. Do not add implicit conversions that make result handling ambiguous.
8. Review changes to field types, order, layout, constructors, and enum representation for source and binary compatibility.
9. Keep the header self-contained and limited to the standard-library dependencies it actually needs.
10. Keep logging, allocation-heavy diagnostics, global registration, transport code, and runtime behavior out of this value type.

If a future contract needs a stable numeric wire code, a structured error object, retry hints, a causal chain, or a source location, design that as an explicit compatible extension with its own ownership and versioning policy. Do not smuggle it into `message` or rely on compiler-specific object layout.

## 14. Usage patterns

### 14.1 Inspect status and preserve diagnostics

```cpp
EventResult result = bus.Publish(event);

if (result.status == EventStatus::Delivered) {
    ReportDelivered(result.delivered);
} else if (result.status == EventStatus::NoSubscribers) {
    ReportNoMatchingSubscribers();
} else {
    ReportEventFailure(result.status, result.message);
}
```

### 14.2 Treat asynchronous admission separately from completion

```cpp
EventResult admission = bus.PublishAsync(
    event,
    {},
    [](const EventResult& completion) {
        // This is the dispatch outcome, not the earlier queue-admission result.
        HandleCompletion(completion.status,
                         completion.delivered,
                         completion.message);
    });

if (admission.status == EventStatus::AcceptedQueued) {
    // The queue accepted the work. Do not report it as delivered yet.
} else {
    // Admission failed or was otherwise not queued.
    HandleAdmissionFailure(admission.status, admission.message);
}
```

### 14.3 Do not assume a failed result means zero side effects

```cpp
if (result.status == EventStatus::ListenerFailed ||
    result.status == EventStatus::ConsumerOverloaded) {
    if (result.delivered != 0) {
        // Some listener deliveries completed. Recovery must account for them.
    }
}
```

These examples illustrate the result contract. Use the exact EventBus overloads and callback lifetimes documented by the API being consumed.

## 15. Required verification

The result contract should be protected by tests that exercise observable behavior rather than merely checking that the header compiles.

### Type and header checks

- Include `EventResult.hpp` directly from a minimal translation unit.
- Verify that `EventStatus` and `EventResult` are available in `GPlatform::Events`.
- Verify the result can be copied and moved as intended.
- Verify explicit boolean conversion has the same truth value as `Accepted()`.

### Status mapping checks

- Verify each accepted status returns true from `Accepted()`.
- Verify every non-accepted status returns false.
- Verify `NoSubscribers` is accepted while its delivery count can be zero.
- Verify queue admission and completion are represented by distinct results.
- Verify `Stored` is not interpreted as remote delivery.

### Field and factory checks

- Verify default field values and the documented default status.
- Verify `Failure` preserves the supplied failure status and owns the message.
- Verify `Failure` initializes delivery count and sequence to zero.
- Verify code reporting partial failure preserves a non-zero delivery count.
- Verify sequence zero is treated as unavailable rather than a global ordering value.

### Integration and failure checks

- Verify synchronous success, no-subscriber, and listener-failure outcomes.
- Verify asynchronous queue admission followed by a separate completion result.
- Verify queue-full, timeout, and stopped outcomes.
- Verify schema/validation and authorization rejections.
- Verify storage and transport failures retain their distinct classifications.
- Verify consumer overload can report partial delivery where applicable.
- Verify no result message leaks secrets or is parsed as a machine-readable code.

The repository's EventBus core and tests are the authoritative integration evidence. Focused tests for this header should complement, not duplicate, the owning components' behavioral tests.

## 16. Acceptance criteria

The contract is complete when:

1. Every status has one documented, stable meaning.
2. The accepted-status set is explicit and consistent with boolean conversion.
3. Queue admission, synchronous dispatch, durable storage, and remote delivery are not conflated.
4. Partial delivery remains observable even when the overall result is not accepted.
5. `delivered` and `sequence` have bounded, non-overstated semantics.
6. Diagnostic text is useful to humans but never used as a machine contract.
7. Retry decisions remain owned by the relevant retry/delivery policy.
8. Exception and result failure channels remain distinct.
9. The type is a self-contained value with no hidden runtime behavior.
10. API/ABI and distributed-protocol evolution are explicit and testable.

## 17. Related contracts

- `EventError.hpp` — EventBus exception hierarchy and exception-based failure boundaries.
- `EventContext.hpp` — event identity, metadata, sequence, classification, and context validation.
- `Event.hpp` — typed event envelope and construction.
- `EventBusTypes.hpp` — EventBus lifecycle and snapshots that use EventResult-related types.
- `EventQueue.hpp` / `EventQueuePolicy.hpp` — queue admission, capacity, timeout, and overflow behavior.
- `EventDispatcher.hpp` and `detail/DispatchEngine.hpp` — listener invocation and fan-out outcome.
- `EventMiddleware.hpp` / `EventMiddlewarePipeline.hpp` — middleware continuation and rejection.
- `EventOutbox.hpp`, `EventJournal.hpp`, and `EventCheckpointStore.hpp` — persistence and replay boundaries.
- `EventDeliveryExecutor.hpp`, `EventRetryPolicy.hpp`, and `EventRetryScheduler.hpp` — retry and deferred delivery policy.
- `EventFailureHandler.hpp` / `EventDeadLetterStore.hpp` — failure capture and dead-letter handling.
- `Distributed/DistributedEventAcknowledgement.hpp` and transport contracts — remote acknowledgement and transport outcomes.
- `detail/EventBusCore.hpp` — orchestration that produces EventResult values.
- `tests/EventCoreTests.cpp` — observable synchronous, asynchronous, partial-delivery, overload, and subscriber-snapshot behavior.

---

**Normative reminder:** This document defines the intended public contract of `EventResult.hpp`. It describes what callers must be able to rely on, not a claim that every possible status path or guarantee is already fully implemented. The producing EventBus API remains responsible for reporting truthful outcomes, preserving partial progress, and never upgrading admission or storage into a stronger delivery guarantee.
