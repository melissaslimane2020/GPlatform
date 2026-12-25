# EventId.hpp — Event Identity Contract

## 1. Purpose and architectural ownership

`EventId.hpp` defines the foundational identity primitive used by the Level 1 EventBus. Its responsibility is deliberately narrow: represent one event identity as a strongly typed value and provide the EventBus' default in-process ID allocation entry point.

The owning system is:

- **Level:** Level 1 — Foundation.
- **System:** `Levels/Level_1_Foundation/EventBus/`.
- **Public header:** `include/GPlatform/Events/EventId.hpp`.
- **Namespace:** `GPlatform::Events`.
- **Language contract:** C++20.
- **Primary consumers:** `EventContext`, durable outbox records, distributed event envelopes, event history filters, dead-letter/recovery paths, and peer-side duplicate detection.

This header is an identity contract, not an event registry, delivery sequence, timestamp source, persistence service, distributed ID service, or idempotency policy. Those responsibilities belong to their respective EventBus components.

## 2. What this file must guarantee

A correct, production-grade EventId contract must make the following properties explicit and stable:

1. **Strong typing:** an event ID must not be interchangeable implicitly with an arbitrary integer, a delivery sequence, a correlation ID, or a trace ID.
2. **Reserved invalid value:** zero represents an invalid/unassigned ID. A valid ID is nonzero.
3. **Value semantics:** copying or moving an EventId preserves its identity. Equality compares the represented identity, not object address.
4. **No accidental generation:** constructing an EventId from a numeric value represents that exact value; it must not silently allocate another identity.
5. **Defined allocation semantics:** the default generator returns a fresh, nonzero value for every successful call within its documented uniqueness domain.
6. **Concurrency safety:** simultaneous calls to the default generator must not return the same value within that domain.
7. **Exhaustion safety:** the allocator must never wrap to zero or reuse an earlier ID. Exhaustion must be an explicit failure.
8. **No false ordering promise:** numeric order is not event creation time, publication order, journal order, causality, or delivery order.
9. **No false durability promise:** a process-local generated ID is not automatically unique across process restarts, machines, independently running processes, or independently loaded copies of a module.
10. **Stable representation contract:** any persistence or wire format must specify width, byte order, versioning, validation, and compatibility independently of the in-memory C++ type.

These guarantees must be reflected in implementation, tests, and every public API that accepts or emits an EventId.

## 3. Public API and current representation

The current public surface is intentionally small:

| Element | Meaning |
|---|---|
| `EventId::value` | The unsigned 64-bit numeric representation. |
| `EventId::operator bool()` | Explicit validity test; false when the value is zero. |
| `operator==(EventId, EventId)` | Value equality. |
| `NextEventId()` | Default ID allocator. |

The current type is an aggregate containing a `std::uint64_t` initialized to zero. It currently includes `<atomic>`, `<cstdint>`, `<limits>`, and `<stdexcept>`.

The header currently implements allocation with a function-local `static std::atomic<std::uint64_t>` initialized to 1. It uses a compare/exchange loop with relaxed memory ordering and throws `std::overflow_error` when its counter reaches the terminal condition.

This describes the present API and implementation, not a claim that all guarantees in this document are already fulfilled across every deployment topology.

## 4. Identity semantics and invalid state

### 4.1 Zero is never a valid event identity

The zero value is the default/unassigned state:

```cpp
EventId invalid{};
if (!invalid) {
    // No event identity has been assigned.
}
```

A consumer must not persist, publish, acknowledge, deduplicate, or route an event as though a zero ID were valid. Public boundaries must validate IDs before accepting externally supplied or deserialized records.

An API that accepts EventId must define whether an invalid ID is rejected, treated as absent, or used only as an initialization state. It must not leave that interpretation implicit.

### 4.2 Identity is not sequence

An EventId answers: **which event is this?**

A sequence answers: **where does this event sit in a particular ordered stream?**

These concepts must remain separate. EventBus checkpointing and distributed peer processing use scoped sequence values; their order is meaningful only within the documented stream key. A higher EventId must never be used as evidence that an event is newer, causally later, or safe to process after another event.

### 4.3 Identity is not idempotency policy

An EventId can be one key used by an outbox, a peer-state store, or a consumer's deduplication ledger. It does not, by itself, guarantee exactly-once side effects. The persistence boundary must atomically record the identity with the corresponding state transition where that guarantee is required.

## 5. Allocation contract

### 5.1 Required behavior

The default generator should satisfy this contract:

- Start from a documented nonzero initial value.
- Return each allocated value at most once within the generator's declared uniqueness domain.
- Be safe for concurrent callers.
- Never return zero.
- Never silently wrap or recycle values.
- Report exhaustion through a documented failure mechanism.
- Keep allocation independent of event payloads, callbacks, EventBus lifecycle, and delivery state.
- Avoid implying that allocation order is a globally meaningful event sequence.

The allocation operation must not be used as a synchronization primitive for unrelated memory. Relaxed atomic ordering is sufficient for uniqueness of the counter itself when no other state is published through that atomic. If the implementation later couples ID allocation to other state, that coupling requires a separate memory-ordering design.

### 5.2 Current exhaustion boundary

The current implementation rejects when the observed counter is zero or equal to `std::numeric_limits<std::uint64_t>::max()`, then increments by one only after a successful compare/exchange. Consequently, the maximum representable value is not issued by the current implementation; the last successful value is one less than that maximum. This is a conservative exhaustion boundary and must be documented and tested rather than mistaken for full use of the numeric range.

The implementation must never change this boundary silently if persisted or externally exchanged IDs depend on it.

### 5.3 Exception behavior

The current `NextEventId()` signature can throw `std::overflow_error` on exhaustion. This matters beyond direct callers: `EventContext` initializes its `id` member by calling `NextEventId()`, so default construction of an EventContext can also fail if the generator is exhausted.

The public contract must preserve one clear policy:

- either keep the exception-based contract and document the propagation path, or
- introduce a separately designed result-returning allocation API and migrate callers deliberately.

Do not catch exhaustion and substitute zero, a constant, a timestamp, or a reused ID. Do not claim that an exception-free API exists unless it is actually implemented.

## 6. Uniqueness domain, process lifetime, and distributed use

The current generator is a function-local static counter. It is suitable as a simple process-local allocator under the normal C++ program linkage model, but it is not a distributed identity authority.

The following are not guaranteed by this implementation:

- uniqueness across two independent processes;
- uniqueness after a process restart;
- uniqueness across machines or containers;
- uniqueness across independently loaded shared libraries that each contain their own copy of the EventBus implementation;
- collision-free merging of independently generated event histories;
- stable identity when a process forks after the generator has already allocated IDs.

Therefore, systems that merge, persist, replicate, or exchange events across independent producers must define an explicit producer identity and collision strategy at the owning boundary. If a deployment requires globally unique IDs, it must adopt and test a globally scoped ID scheme or a durable namespace/counter allocation service. Merely serializing the current 64-bit value does not make it globally unique.

The EventBus distributed envelope carries EventId separately from sequence, producer identity, peer identity, and idempotency metadata. That separation must be preserved. A receiver must validate the incoming ID and apply its own durable duplicate/replay policy; it must not assume that a sender's local counter establishes global ordering.

## 7. Persistence and wire-format rules

EventId's in-memory representation is not a complete storage or network protocol.

Any component that persists or serializes an ID must:

- encode the numeric value with an explicitly defined width and byte order;
- reject zero where a valid event identity is required;
- reject truncated or malformed encodings;
- apply the enclosing record's version and size limits;
- preserve the exact value through encode/decode and journal recovery;
- avoid converting through floating-point representations;
- avoid locale-dependent text formatting;
- preserve compatibility with existing journal and envelope versions.

The current distributed envelope encodes the ID as an eight-byte integer and validates that the decoded ID is nonzero. The EventOutbox also uses the numeric ID as a key in its in-memory pending and retained-identity maps. Those components own their respective persistence and compatibility rules; EventId.hpp must not grow a second serializer or storage engine.

A persisted ID is an opaque identity token. It must not be interpreted as a timestamp, sequence, secret, authorization token, or proof that a publisher is trusted.

## 8. Equality, hashing, ordering, and formatting

Equality is part of the core value contract and must remain consistent with the numeric representation.

The current header does not define a hash specialization, ordering operators, string conversion, parsing, or a public serialization helper. Callers must not assume those facilities exist.

If hashing is added, it must be consistent with equality and must not be used as the identity itself. If ordering is added for containers, documentation must state that it is only a deterministic numeric ordering, not temporal or causal ordering. If text conversion is added, parsing must reject zero and malformed or out-of-range input when a valid identity is required.

Avoid adding convenience operators that permit implicit conversion to or from `std::uint64_t`; they weaken the type boundary that EventId exists to provide.

## 9. Ownership and dependency boundaries

EventId belongs to the Level 1 EventBus public contract.

It may be consumed by other Level 1 EventBus components and higher-level systems through the exported EventBus interface. It must not depend on:

- EventBus runtime instances or lifecycle managers;
- queues, dispatchers, subscriptions, listeners, or callbacks;
- EventJournal, EventOutbox, EventHistory, or peer-state storage;
- operating-system clocks, random APIs, sockets, or platform-specific services;
- Level 2+ project, scene, editor, rendering, or application layers.

This keeps the identity primitive usable in headers and low-level records without pulling runtime or platform dependencies into every consumer.

The owning EventBus CMake target publishes the include directory and installs the `include/GPlatform/Events` directory. The header must remain self-contained and must compile for downstream consumers through the exported target, not only inside the repository's own source tree.

## 10. Thread safety and performance expectations

The default allocator must support concurrent calls without a data race and without duplicate successful returns within its declared uniqueness domain.

The current compare/exchange loop is lock-free only if the platform's atomic implementation is lock-free; the public contract must not claim universal lock-freedom. It should make no unnecessary allocation, I/O, logging, or blocking calls. Contention may cause retries, but a successful call must still return a unique nonzero value.

The EventId value itself is an ordinary value type. Concurrent mutation of the same EventId object is not made safe by the generator's atomic counter. Ownership and synchronization of objects containing an EventId remain the responsibility of their owning components.

## 11. Required verification strategy

A dedicated `EventIdTests.cpp` should be registered in `Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt` and linked against the owning EventBus target. The current suite has broad EventBus, outbox, history, distributed, and concurrency coverage, but a dedicated, direct EventId contract suite should own the primitive's acceptance criteria.

At minimum, tests should cover:

| Area | Required assertion |
|---|---|
| Default state | A value-initialized EventId is zero and evaluates false. |
| Valid state | A nonzero EventId evaluates true. |
| Equality | Equal numeric values compare equal; different values do not. |
| Strong typing | No implicit integer conversion is introduced. |
| Sequential allocation | Repeated successful calls return nonzero, distinct values. |
| Concurrent allocation | Many threads allocate IDs concurrently; every returned value is unique and nonzero. |
| Exhaustion | A testable allocator state at the terminal boundary fails explicitly and never wraps or reuses an ID. |
| Context integration | A default EventContext receives a valid ID; explicitly supplied valid IDs are preserved. |
| Persistence round-trip | Outbox/journal/envelope round-trips preserve the exact ID. |
| Invalid external input | A zero ID is rejected at boundaries that require a valid event identity. |
| Restart semantics | Tests and documentation demonstrate that process-local generation is not a cross-restart uniqueness guarantee. |

The exhaustion test should not attempt to consume the real 64-bit range. The allocator logic should be factored or parameterized internally so the boundary can be tested deterministically without exposing mutable global counter state in the public API.

Concurrency tests should verify uniqueness using a synchronized result collection or thread-local batches merged after joining. They must not infer uniqueness from the returned order.

### Build and test registration

The EventBus CMake target requires C++20. The EventBus test suite is controlled by `GPLATFORM_EVENTS_BUILD_TESTS`; concurrency/stress coverage has its own opt-in switch. A dedicated EventId test should be part of the normal deterministic EventBus test suite, while large contention/soak variants may remain opt-in.

The repository's test ownership policy requires tests to live beside the owning system and link its exported target. Do not place EventId tests in repository-root legacy test directories or compile duplicate production implementations into test executables.

## 12. Diagnostics, security, and privacy

EventId is an opaque identifier, not a credential. Possession of an ID must not authorize reading, deleting, acknowledging, replaying, or redriving an event. Those operations must continue to enforce the EventBus' authentication and authorization contracts.

Diagnostic output may include an EventId when useful for correlation, subject to the enclosing event's data-classification and redaction policy. Do not assume that an opaque numeric ID makes surrounding metadata non-sensitive. Do not serialize payloads or confidential context merely to make an ID traceable.

Logs should distinguish an invalid/missing ID from a valid ID and should avoid reporting allocator internals or sensitive event payloads.

## 13. API evolution and compatibility

Changes to the width, zero sentinel, construction semantics, equality, generator behavior, or exception contract are public API changes.

Before changing them:

1. inspect all EventBus consumers and persistence formats;
2. inspect outbox, journal, distributed envelope, dead-letter, history, and peer-state compatibility;
3. define migration and mixed-version behavior;
4. add tests for old and new representations where persistence is involved;
5. update the exported package and public documentation;
6. verify downstream consumer compilation.

Do not repurpose the 64-bit value as a composite of timestamp, node ID, or sequence without an explicit versioned design and compatibility plan. Do not add a second ID generator elsewhere in EventBus.

## 14. Known implementation gaps to keep visible

The current header is compact and provides a nonzero value type plus an atomic process-local allocator. The following are not established by the header alone and must not be advertised as existing capabilities:

- globally unique IDs across processes or machines;
- persistence or restoration of the generator counter;
- collision prevention after restart;
- configurable producer namespaces;
- deterministic/injectable ID allocation for tests;
- a dedicated EventId contract test suite;
- hash, ordering, formatting, parsing, or serializer APIs;
- a formal public ABI guarantee for the layout of EventId.

These are explicit design boundaries, not permission to add speculative machinery to this small header. Add only the capabilities required by a demonstrated EventBus contract, and keep their ownership in the appropriate component.

## 15. Usage examples

### Inspect validity

```cpp
#include <GPlatform/Events/EventId.hpp>

using GPlatform::Events::EventId;

EventId id{42};
if (id) {
    // A nonzero identity is present.
}
```

### Allocate a process-local ID

```cpp
#include <GPlatform/Events/EventId.hpp>

const GPlatform::Events::EventId id = GPlatform::Events::NextEventId();
// id is nonzero and unique within the generator's documented process-local domain.
```

### Keep identity separate from stream sequence

```cpp
#include <GPlatform/Events/EventContext.hpp>

GPlatform::Events::EventContext context;
context.eventType = "asset.imported";
context.sequence = 17; // Stream position, not the EventId.
```

The examples show the current public API. They do not imply cross-process uniqueness, durable allocation, or exactly-once delivery.

## 16. Definition of done

The EventId contract is ready for production use when:

- the public type remains strongly typed and value-semantic;
- zero is consistently rejected wherever a real event identity is mandatory;
- allocation is unique and concurrency-safe within its explicitly documented domain;
- exhaustion is deterministic, observable, and non-wrapping;
- callers do not confuse identity with ordering, causality, correlation, or idempotency;
- persistence and distributed components preserve the exact ID and enforce their own compatibility/replay rules;
- direct unit and concurrency tests exercise the contract;
- the header is self-contained and installed through the owning EventBus package;
- public documentation accurately distinguishes process-local guarantees from distributed guarantees.

**Core rule:** EventId identifies an event. It does not tell the system when the event happened, where it belongs in a stream, who is authorized to act on it, or whether its side effects have already been committed.
