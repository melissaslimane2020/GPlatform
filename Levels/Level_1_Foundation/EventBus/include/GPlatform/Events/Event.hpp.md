# Event.hpp — Event Value Envelope Contract

> **Document type:** Normative design and API contract  
> **Owning system:** Level 1 — Foundation / EventBus  
> **Canonical header:** `include/GPlatform/Events/Event.hpp`  
> **Namespace:** `GPlatform::Events`  
> **Language baseline:** C++20  
> **Status:** Defines the intended public contract of the event value envelope. It is not a claim that every system-level EventBus capability is implemented or verified.

## 1. Purpose and architectural position

`Event.hpp` defines the smallest typed value that carries an event payload together with the context required to identify, correlate, route, validate, observe, and govern that event.

The envelope is deliberately independent of any particular queue, worker, transport, journal, database, UI, or domain subsystem. It is a public value contract used at the boundary between event production and the EventBus delivery pipeline. It must remain lightweight, predictable, portable, and usable without starting an EventBus instance.

The canonical public type is:

```cpp
template<EventType T>
struct Event final {
    T payload;
    EventContext context;
};
```

The canonical construction helper is:

```cpp
template<class T>
    requires EventType<std::decay_t<T>>
Event<std::decay_t<T>> MakeEvent(
    T&& payload,
    EventContext context = {});
```

The header is part of the exported EventBus public include surface and is also exposed through the `GPlatform/Events/Events.hpp` umbrella header. Consumers should link the owning EventBus target and include the canonical owner-provided include root; they must not create or depend on a shadow copy of this contract.

## 2. Ownership and responsibility

EventBus, owned by Level 1 Foundation, owns the generic event-envelope contract. The envelope itself owns only its two value members:

- `payload`: the typed domain fact or notification being communicated.
- `context`: the event identity and metadata used by the platform's event infrastructure.

The producer owns the meaning and validity of its payload type. The EventSchema specialization for that type owns its stable schema identity, version, compatibility declaration, payload constraints, classification and schema-level policy metadata. EventBus owns admission, routing, dispatch, delivery policy, retry, persistence and transport behavior according to their respective contracts.

Higher levels may define their own event payload structures and schema specializations. They must not redefine `Event`, duplicate `EventContext`, or introduce a competing generic envelope.

## 3. What this type is, and what it is not

`Event<T>` is:

- a strongly typed, owning value envelope;
- a pairing of one payload value with one event-context value;
- transport-neutral and independent of queue implementation;
- suitable for explicit construction and transfer through C++ APIs;
- a boundary object whose context travels with its payload.

It is not:

- an EventBus, dispatcher, queue, subscription, or callback;
- a persistent record format or a network wire format;
- a schema registry or a schema compatibility engine;
- a transaction, delivery receipt, acknowledgement, or exactly-once guarantee;
- a domain aggregate, authoritative database record, or replacement for the producer's source of truth;
- a security boundary by itself.

Serialization, durable journaling, distributed framing, replay, authorization, and delivery guarantees belong to their dedicated EventBus contracts. The in-memory C++ layout of `Event<T>` must never be treated as a stable binary or network representation.

## 4. Payload type contract

The `EventType<T>` constraint defines the minimum C++ eligibility of a payload type: it must be an object type and be destructible. This is a compile-time admissibility rule, not a complete statement that the payload is serializable, schema-registered, safe to persist, or suitable for distributed delivery.

A payload type intended for production use should satisfy the following design requirements:

1. **Own its data.** Its value must not depend on borrowed memory whose lifetime can end before all synchronous or asynchronous consumers finish.
2. **Have defined value semantics.** Copy/move construction and destruction must behave predictably. If a payload is move-only, every relevant producer, queue, fan-out, retry, and persistence path must explicitly support that ownership model before it is used there.
3. **Be self-contained.** Do not embed references, raw owning pointers, transient UI objects, thread-affine handles, or process-local addresses as if they were portable event data.
4. **Represent a fact or notification.** Prefer immutable-by-convention data describing what happened over a mutable command object whose repeated execution could produce unintended side effects.
5. **Bound its resource footprint.** Payload size and nested allocations must be compatible with the applicable schema, queue, serialization, and storage budgets.
6. **Avoid hidden behavior.** Construction, copying, moving, and destruction should not perform network calls, persistence, global registration, or other surprising side effects.
7. **Keep domain ownership clear.** The payload describes domain data; it does not transfer ownership of the domain's authoritative state to EventBus.

A payload may be a simple aggregate or a richer value type. The envelope must not impose a universal serialization strategy or require every local-only event to be wire-serializable.

## 5. Event context contract

`EventContext` is the metadata companion to the payload. Its canonical definition is in `EventContext.hpp`; this header embeds it by value rather than maintaining a second metadata model.

The context is expected to carry, where applicable:

- **Identity:** a unique `EventId` for the logical event.
- **Creation and publication time:** creation time and distinct publication clock values.
- **Causality:** correlation, trace, span, parent-span, and causation identifiers.
- **Ordering:** sequence and schema-version metadata.
- **Type and origin:** stable event type name, source, and producer identity.
- **Routing scope:** channel, tenant, workspace, project, and partition information.
- **Idempotency:** an explicit idempotency key where the producer's operation requires one.
- **Priority:** the declared event scheduling priority.
- **Data governance:** the event's data-classification label.

These fields have different meanings and must not be conflated. In particular:

- `EventId` identifies the logical event; it is not a delivery-attempt identifier.
- A correlation or trace identifier groups related work; it does not replace event identity.
- `createdAt` records context/event creation time; `publishedAt` and `publishedAtUtc` describe publication timing in their respective clock domains.
- A steady-clock time point is process-local timing data and must not be serialized as a portable wall-clock timestamp.
- `sequence` is meaningful only within the ordering scope and assignment policy that owns it.
- `schemaVersion` is the payload contract version, not the EventBus library version.
- `classification` is a policy input, not proof of encryption, authorization, or access control.

Context must remain internally coherent. Producers should use stable event type names and source identifiers, populate only scopes that are meaningful to the event, and validate context before crossing trust or persistence boundaries. Consumers must not silently reinterpret missing metadata as authorization.

## 6. EventSchema is a separate contract

`EventType<T>` and `EventSchema<T>` solve different problems:

| Contract | Responsibility |
|---|---|
| `EventType<T>` | Minimum C++ object/destruction requirements for use as an in-memory payload type. |
| `EventSchema<T>` | Stable event name, schema version, compatibility, classification, payload limits, durability/retention metadata, consumer policy, and payload validation. |
| `Event<T>` | Carries one payload value and its `EventContext` together. |
| EventSchemaRegistry | Registers and governs schema descriptors and their lifecycle. |
| EventRouter | Applies routing and access policy using event type and context. |

A type being accepted by `EventType` does not mean it has a registered production schema. Before an event is used in a schema-governed, durable, confidential, restricted, or distributed flow, the owning application must register and validate the appropriate schema and satisfy the relevant routing and security policy.

The envelope must not duplicate schema fields in its own layout. The context's `schemaVersion` identifies the version associated with this event instance; the authoritative descriptor remains in the schema contract and registry.

## 7. Construction and forwarding semantics

`MakeEvent` is the preferred convenience factory when an event envelope is needed. Its forwarding-reference parameter accepts an eligible payload expression, while `std::decay_t<T>` selects the stored payload type. This means references and top-level cv-qualifiers from the input expression are not retained as the envelope's payload type.

The factory must:

- preserve the input value category when constructing the stored payload;
- construct the payload exactly as required by the selected payload type's copy/move operations;
- move the supplied context into the returned envelope;
- use a default-created `EventContext` when no context is supplied;
- return the complete envelope by value;
- allow construction failures to propagate rather than manufacturing a partially valid event.

Example:

```cpp
#include <GPlatform/Events/Event.hpp>

struct AssetImported {
    std::uint64_t assetId{};
    std::string canonicalUri;
};

GPlatform::Events::EventContext context;
context.eventType = "gplatform.asset.imported";
context.source = "editor.asset-import";

auto event = GPlatform::Events::MakeEvent(
    AssetImported{42, "project://assets/vehicle.glb"},
    std::move(context));
```

Direct aggregate construction remains available when explicit construction is clearer:

```cpp
GPlatform::Events::Event<AssetImported> event{
    AssetImported{42, "project://assets/vehicle.glb"},
    context
};
```

Callers should create the context at the point where the logical event is formed, not reconstruct a new identity each time the same logical event is retried. A retry of the same logical event must preserve its event identity; a genuinely new occurrence must receive a new identity.

## 8. Value ownership, lifetime, and mutation

Both members are stored by value. The envelope therefore owns its payload object and its context object, subject to the ownership semantics of their member types. It does not automatically deep-copy resources referenced internally by a payload.

The event producer should finish constructing a coherent payload and context before handing the envelope to infrastructure. Once accepted for publication, the event should be treated as a stable snapshot: middleware and consumers must not mutate shared event state in a way that changes what another consumer observes. If a transformation is explicitly permitted by the pipeline, it must produce a well-defined replacement value and preserve the identity/causality rules of the operation.

The public aggregate representation does not itself provide synchronization or enforce immutability. Thread safety is established by the owning EventBus delivery contract and by payload value semantics. A payload with mutable shared state must provide its own synchronization and must not rely on the envelope to make that state safe.

The envelope must not retain references to stack-local producer variables. Asynchronous delivery must use an ownership model that keeps the payload and context alive until the accepted work has completed or has been safely cancelled/rejected.

## 9. Validation and failure boundaries

Construction of an envelope is not equivalent to successful publication. A successfully constructed `Event<T>` only proves that C++ construction completed.

The complete event-admission path must separately address:

1. payload-specific validation through the applicable schema;
2. context structural validation and metadata-size limits;
3. stable schema registration and version compatibility;
4. routing, scope, consumer and classification policy;
5. queue capacity and backpressure;
6. serialization and persistence requirements, when enabled;
7. delivery and failure policy after admission.

Failures must remain explicit and observable at the layer that owns the check. The envelope must not silently repair invalid IDs, invent missing source/type metadata, downgrade classification, truncate payloads, or convert a failed validation into an accepted event.

The default construction of `EventContext` can allocate a new event identity and capture a creation timestamp. Identity exhaustion or other construction failures must propagate to the producer; callers must not treat a failed construction as a valid event.

## 10. Time, identity, and retry invariants

The following invariants govern correct use of the envelope:

- One logical event has one stable `EventId` across its delivery attempts and durable retry lifecycle.
- A new logical occurrence receives a new `EventId`, even when its payload bytes happen to match an earlier event.
- Idempotency keys are scoped by the owning operation/store contract and must not be assumed globally unique without that contract.
- Causation identifies the event or action that caused this event; correlation groups a larger workflow; neither substitutes for the event's own ID.
- Creation time must not be rewritten merely because publication or delivery is retried.
- Publication time is set by the publishing lifecycle and must not be fabricated by a producer to make an event appear earlier.
- Ordering sequence values must be assigned by the component that owns the relevant ordering domain.
- Clock-domain conversions must be explicit; monotonic clock values are not wall-clock dates.

## 11. Security, privacy, and data governance

The envelope is a carrier, not a security mechanism. The payload and context may contain identifiers and business data, so producers and consumers must apply data minimization.

- Set classification to the actual sensitivity of the event, not merely the sensitivity of the most convenient consumer.
- Do not put credentials, access tokens, private keys, or secret material in payloads or context metadata.
- Do not place unrestricted personal or confidential content in trace, source, channel, or diagnostic strings.
- Treat tenant, workspace, project, partition, and producer identifiers as untrusted input at external boundaries.
- Enforce authorization and consumer allowlists in the router/schema/security layers; the presence of a scope field does not grant access.
- Apply redaction and retention at the persistence/audit boundary according to the governing schema and storage policy.
- Never infer that an event is safe to distribute because it is representable as a C++ value.

## 12. Integration boundaries

The envelope participates in a larger pipeline without owning its stages:

```text
Domain producer
    |
    | payload + EventContext
    v
Event<T> / MakeEvent<T>
    |
    v
EventBus admission
    |
    +--> schema validation and registry policy
    +--> context validation and routing
    +--> middleware and delivery policy
    +--> bounded queue / synchronous dispatch
    +--> optional journal, outbox, retry and recovery
    +--> optional distributed encoding and transport
    |
    v
Typed subscribers / consumers
```

The diagram describes responsibility boundaries, not a promise that every event traverses every stage. Local transient events may require no durable or distributed path. Durable or distributed behavior must be opted into and governed by the corresponding schema, configuration, and subsystem contracts.

The EventBus public facade and its implementation own publication and delivery semantics. `Event.hpp` must not acquire dependencies on worker threads, OpenSSL, sockets, filesystem APIs, database APIs, UI frameworks, or platform-specific headers.

## 13. Public-header and compatibility requirements

As a public header, `Event.hpp` should remain:

- self-contained with respect to the standard and project declarations it uses;
- free of implementation-only dependencies;
- valid under the repository's C++20 baseline;
- portable across supported compilers and platforms;
- free of non-inline, non-template definitions that would create multiple-definition hazards;
- consistent with the installed include path `GPlatform/Events/Event.hpp`;
- compatible with the EventBus umbrella header and exported owner target.

Changes to the template signature, payload constraints, member names/order, aggregate properties, or construction semantics are public API changes. Review all consumers, examples, tests, install/export rules, and compatibility expectations before changing them. Do not introduce a second event-envelope abstraction to avoid updating the canonical contract.

## 14. Verification expectations

The owning EventBus test suite should maintain focused compile-time and runtime coverage for this contract. At minimum, verification should cover:

| Area | Required evidence |
|---|---|
| Type constraints | Eligible object payloads compile; non-object and non-destructible payloads are rejected at compile time. |
| Stored type | Lvalue, const lvalue, and rvalue inputs produce the expected decayed payload type. |
| Forwarding | Copy and move behavior matches the payload type's capabilities; no accidental reference payload is stored by the factory. |
| Context transfer | Explicit context values survive construction; omitted context produces a valid default context. |
| Identity | Independently created logical events receive distinct IDs; moving an envelope preserves its context identity. |
| Failure | Payload/context construction failures propagate; no partial-success result is returned. |
| Header usability | The header compiles when included directly, without relying on include order from the umbrella header. |
| Integration | A constructed event can enter the supported publication path with its context preserved according to the EventBus contract. |
| Lifetime | Asynchronous delivery does not outlive the payload/context ownership retained by the accepted work. |

Tests must be registered with the Level 1 EventBus owner and link its exported target. Test source existence is not proof of execution; reports must state which commands actually ran and their results. ThreadSanitizer, AddressSanitizer, stress, and platform-specific checks should be used where supported and reported separately.

## 15. Acceptance criteria for the contract

The Event.hpp contract is satisfactory when all of the following are true:

- A single canonical typed envelope pairs one payload with one context.
- Payload eligibility is a clear compile-time C++ rule, distinct from schema governance.
- Construction preserves value-category semantics and returns an owning value envelope.
- Event identity, causality, timing, schema version, routing scope, priority, and classification retain distinct meanings.
- The envelope remains independent of transport, storage, scheduling, and UI implementations.
- Publication, validation, routing, persistence, and delivery failures are owned by their appropriate layers and remain observable.
- Public-header portability, installation, compatibility, and lifetime expectations are testable.
- Documentation does not claim delivery, durability, security, or exactly-once guarantees that belong to other components.

## 16. Related canonical contracts

- `EventContext.hpp` — event identity, timing, causality, routing metadata, classification and context validation.
- `EventSchema.hpp` — payload type eligibility, schema descriptors, compatibility, classification and schema validation.
- `EventSchemaRegistry.hpp` — schema registration and governed schema lifecycle.
- `EventRouter.hpp` — scope-aware routing and route-policy enforcement.
- `EventBus.hpp` and `detail/EventBusCore.hpp` — public publication/subscription facade and runtime implementation.
- `Events.hpp` — public EventBus umbrella header.
- `Levels/Level_1_Foundation/EventBus/README.md` — EventBus system-level vision and operational contracts.
- `Levels/Level_1_Foundation/README.md` — Level 1 Foundation ownership and product-level requirements.
- `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md` — repository-wide domain ownership boundaries.
- `Levels/TEST_OWNERSHIP.md` — test placement and suite ownership.

---

**Normative note:** This document specifies the intended engineering contract of `Event.hpp`. Where an implementation, build, or runtime guarantee has not been independently verified, this document must be read as a requirement rather than evidence that the guarantee is already delivered.
