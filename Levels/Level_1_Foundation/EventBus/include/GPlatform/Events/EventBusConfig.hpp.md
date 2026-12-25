# EventBusConfig — Runtime Configuration Contract

## 1. Purpose and authority

This document defines the intended production-grade contract of:

`include/GPlatform/Events/EventBusConfig.hpp`

The header owns the configuration value used to construct one Level 1 Foundation EventBus instance. It is the single place where a host selects queue admission behavior, worker capacity, schema enforcement, event-context requirements, authentication requirements, persistent route-policy bootstrap, and optional access/audit services.

This is a configuration contract, not an implementation guide for the queue, router, schema registry, security provider, or dispatcher. Those components remain independently owned by their respective EventBus components. Configuration selects their behavior; it must not duplicate their state or take over their responsibilities.

The header's declarations are authoritative for exact C++ names and types. This document defines the semantics that those declarations and the constructor must preserve. Any change to a field, default, validation rule, or startup guarantee must update this document and the relevant contract tests in the same change.

## 2. Public identity

| Property | Contract |
|---|---|
| Public include | `<GPlatform/Events/EventBusConfig.hpp>` |
| Namespace | `GPlatform::Events` |
| Public type | `GPlatform::Events::EventBusConfig` |
| Kind | Copyable/movable configuration value, subject to its callable and shared-service members |
| Language | C++20 |
| Owner | Level 1 Foundation / EventBus |
| Consumed by | `EventBus` / `Detail::EventBusCore` during construction |
| Related queue contract | `EventQueuePolicy` |
| Related security contract | `EventAccessController`, `EventAuditSink` |
| Related routing contract | `EventRouter` persistent policy bootstrap API |

The configuration is per EventBus instance. It is not a process-global singleton, mutable global policy registry, or a replacement for domain-owned configuration.

## 3. Responsibility boundaries

### 3.1 Responsibilities

EventBusConfig must:

- express the supported construction-time policy of one EventBus instance;
- provide safe, documented defaults for ordinary local event traffic;
- make security-sensitive requirements explicit and opt-in;
- hold references to host-provided security and audit services without owning their implementations;
- validate combinations of fields before the EventBus starts accepting work;
- make startup requirements deterministic and fail closed when a required dependency is absent;
- remain immutable in effect after construction, because the EventBus takes a configuration snapshot;
- expose enough policy to make runtime behavior predictable without exposing internal worker, queue, or registry state.

### 3.2 Explicit non-responsibilities

EventBusConfig must not:

- implement queueing, dispatch, retry, routing, schema validation, authentication, authorization, or auditing;
- own event payloads, subscriptions, route rules, schema descriptors, journals, or transport connections;
- create threads or start background work;
- open files or network connections except through an explicitly documented startup callback delegated to the owning service;
- contain credentials, private keys, tokens, secret material, or per-event identity data;
- silently repair invalid configuration by replacing requested values with unrelated defaults;
- expose mutable runtime controls that bypass the owning component's synchronization and lifecycle contracts.

A configuration field is a policy input. The component that owns the corresponding behavior remains responsible for enforcing it.

## 4. Configuration model

The configuration is composed of five policy groups:

1. **Capacity and admission:** queue capacity, overflow behavior, worker count, and enqueue timeout.
2. **Validation and context:** schema validation, source requirements, and registered-schema requirements.
3. **Identity and authorization:** producer/subscriber authentication requirements and the access controller.
4. **Persistent routing:** mandatory persistent route policies and their synchronous bootstrap procedure.
5. **Audit integration:** optional event audit sink.

These groups are related, but their policies must not be conflated. For example, requiring an authenticated producer does not by itself require persistent route policies; requiring a registered schema does not itself authenticate a producer; and installing an audit sink does not itself authorize an operation.

## 5. Field-by-field contract

### 5.1 `queue`

**Type:** `EventQueuePolicy`

**Purpose:** Defines the bounded asynchronous dispatch queue's admission capacity and overflow policy.

**Required semantics:**

- `capacity` is the maximum number of queued work items admitted by the queue, not a promise about total in-flight callbacks or total memory consumed by event payloads.
- Capacity must be greater than zero.
- `RejectNewest` rejects a new enqueue when no capacity is available.
- `DropOldest` may evict the oldest queued item according to the queue's documented ordering rules; it must never silently discard an already executing callback.
- `BlockProducer` waits for admission only within the configured enqueue timeout and must return a clear timeout/closed result when admission cannot complete.
- An invalid enum value is a configuration error. It must not be interpreted as one of the supported policies by accident.
- Queue overflow behavior must be reflected in the returned publication result and metrics.

The queue capacity is a resource limit, not a delivery guarantee. It must be selected together with worker count, consumer admission limits, payload sizes, and the expected burst profile.

### 5.2 `workerCount`

**Type:** `std::size_t`

**Purpose:** Selects the number of EventBus-owned asynchronous dispatch workers.

**Required semantics:**

- Must be greater than zero.
- The number is fixed for the lifetime of the constructed EventBus unless a separately designed runtime resizing API is introduced.
- Workers execute only asynchronous dispatch work owned by EventBus. They do not change the semantics of direct synchronous publication.
- Worker startup occurs only after all construction-time validation and mandatory bootstrap operations succeed.
- Partial worker creation failure must unwind already-created workers and fail construction without leaving joinable threads or a usable half-constructed bus.
- A larger worker count is not automatically better: callbacks must still obey their own thread-safety and execution-context constraints.

### 5.3 `validateSchemas`

**Type:** `bool`

**Default:** `true`

**Purpose:** Controls normal schema validation for event payloads where a schema is registered.

**Required semantics:**

- When enabled, registered schema validation is performed at the documented publication/delivery boundary before the event is accepted for the relevant operation.
- A validation failure is reported as a validation failure; it must not be converted to successful publication.
- Disabling this option must not bypass mandatory security rules, schema identity checks required for durable/distributed operations, payload-size limits, route policy, or any rule imposed by a more restrictive event classification.
- The option does not register schemas and does not make an unregistered event valid.
- The default must remain conservative and safe for general consumers.

### 5.4 `enqueueTimeout`

**Type:** `std::chrono::milliseconds`

**Default:** `250ms`

**Purpose:** Upper bound for a producer waiting for asynchronous queue admission when the selected overflow policy can block.

**Required semantics:**

- A negative duration is invalid.
- Zero means do not wait for queue capacity; it is a non-blocking admission attempt.
- A positive duration is a maximum wait, not a guarantee that an enqueue will succeed.
- Queue closure, cancellation, or shutdown must terminate the wait with an explicit result.
- The timeout must not be reused as a callback execution timeout, shutdown timeout, retry delay, or network timeout.
- Timing must use a monotonic clock internally.

### 5.5 `historyCapacity`

**Type:** `std::size_t`

**Default:** `4096`

**Purpose:** Bounds the in-memory event history retained by the EventBus for inspection and diagnostics.

**Required semantics:**

- Must be greater than zero.
- It limits retained history records, not durable journal records or event payload retention in other stores.
- Reaching capacity follows the history component's documented bounded-retention policy; it must not block event delivery.
- History is diagnostic/operational data and must not be treated as the source of truth for application state.
- The history policy must respect payload classification and redaction rules. Configuration must not imply that sensitive payloads are safe to retain merely because history is enabled.

### 5.6 `requireSource`

**Type:** `bool`

**Default:** `false`

**Purpose:** Requires event context to identify a non-empty source before the relevant publication path accepts the event.

**Required semantics:**

- When enabled, missing or invalid source metadata is a validation failure.
- Source is descriptive provenance, not an authenticated identity.
- A caller-supplied source string must never be treated as proof of identity or authorization.
- The same requirement must be applied consistently to the publication modes covered by the EventBus contract, including asynchronous and durable publication.
- Error reporting must identify the missing context requirement without echoing secrets or sensitive payload data.

### 5.7 `requireAuthenticatedProducer`

**Type:** `bool`

**Default:** `false`

**Purpose:** Requires producer authentication for operations that publish events.

**Required semantics:**

- When enabled, a valid `accessController` is mandatory.
- The controller authenticates the supplied `EventPrincipal`; the EventBus must not trust the caller's `authenticated` flag without invoking the controller.
- A principal that remains unauthenticated after the controller returns success must be rejected.
- Authentication failure or exception must fail the operation closed.
- Authentication is distinct from authorization. A successfully authenticated producer may still be denied permission to publish a specific event type, channel, tenant, workspace, or classification.
- Credentials are transient inputs to the access-control boundary and must not be copied into event history, audit records, logs, or diagnostics.

### 5.8 `requireAuthenticatedSubscribers`

**Type:** `bool`

**Default:** `false`

**Purpose:** Requires subscriber identity authentication and authorization before a subscription becomes active or receives protected events.

**Required semantics:**

- When enabled, a valid `accessController` is mandatory.
- Subscription registration must not become active if authentication or authorization fails.
- Authorization must be evaluated for the subscription operation and the requested event scope; producer authorization is not a substitute.
- Delivery-time checks must remain effective where the contract requires revalidation or where event classification/scope makes it necessary.
- Failure must not leave a partially registered callback, consumer budget, or subscription handle.
- Subscriber credentials must not be retained beyond the lifetime required by the access-control implementation.

### 5.9 `requireRegisteredSchemas`

**Type:** `bool`

**Default:** `false`

**Purpose:** Requires an event type to have a registered schema before it can be accepted through the covered publication paths.

**Required semantics:**

- Missing registration is a validation failure.
- A registered schema must have a stable event name, supported version, owner, classification, and declared limits according to the schema contract.
- This setting does not disable the stronger schema requirements imposed by Confidential/Restricted data, durable delivery, or distributed routing.
- The policy must apply consistently to synchronous, asynchronous, and durable publication. Any intentional exception must be explicit in the relevant API contract and tests.
- Schema registration remains owned by the schema registry; EventBusConfig only selects whether registration is mandatory.

### 5.10 `requirePersistentRoutePolicies`

**Type:** `bool`

**Default:** `false`

**Purpose:** Requires persistent, versioned route-policy state to be loaded and validated before the EventBus becomes operational.

**Required semantics:**

- When enabled, `routePolicyBootstrap` is mandatory.
- Bootstrap executes synchronously during construction, before dispatch workers are created and before the bus can accept publication.
- Bootstrap must enable the route-policy journal and bind every required sensitive/distributed event type to a stable event name and exact expected active policy version.
- Missing journals, malformed records, unhealthy persistence, missing bindings, version mismatches, callback failure, or callback exceptions must fail construction.
- There must be no silent fallback to in-memory routing, unregistered local routing, or an older policy version.
- Once persistent policy mode is active, sensitive/distributed routing must fail closed if persistence is unhealthy or an event type has not been bound.
- The flag is a startup requirement, not a request to create a permissive default policy.
- The callback must not publish events, start detached work, or retain references to temporary construction state.

This option is intended for deployments whose security or delivery contract depends on persistent, auditable route-policy versions. It should not be enabled merely to obtain ordinary in-memory local routing.

### 5.11 `routePolicyBootstrap`

**Type:** `std::function<bool(EventRouter&, std::string&)>`

**Purpose:** Supplies the host-owned synchronous procedure that initializes and verifies persistent route policies.

**Required semantics:**

- The callback receives the EventRouter instance owned by the EventBus being constructed.
- It returns `true` only after all required persistence setup and policy bindings have succeeded.
- It returns `false` with a useful, non-sensitive diagnostic in the output string when initialization cannot be completed.
- It may throw; the EventBus constructor must treat an exception as bootstrap failure and must not start workers.
- The callback must be deterministic for the same deployment configuration and persisted policy state.
- It must validate exact expected policy versions rather than accepting “latest available” implicitly.
- It must not log credentials, keys, event payloads, or other secret material.
- The callback is invoked only when `requirePersistentRoutePolicies` is enabled. When the flag is disabled, a stored callback must not unexpectedly execute.
- The callback's captured objects must outlive its invocation. It must not capture references to stack objects that disappear before EventBus construction completes.
- Host code owns the journal path, backup, access permissions, deployment version expectations, and recovery procedure. EventBusConfig does not own those operational decisions.

### 5.12 `accessController`

**Type:** `std::shared_ptr<const EventAccessController>`

**Purpose:** Supplies the host's authentication and authorization policy implementation.

**Required semantics:**

- The pointer is shared as a lifetime-managed dependency; EventBus does not own the controller's external resources or policy data.
- The controller interface is const so authorization decisions can be requested through a stable policy boundary. Implementations that maintain caches or counters must synchronize their own mutable state.
- A null pointer is valid only when no enabled policy requires authentication/authorization and no event classification or operation independently mandates an access controller.
- The controller must fail closed and provide bounded, non-sensitive diagnostics.
- The controller must not call back into the same EventBus in a way that creates recursive authorization or lock-order deadlocks.
- Authentication and authorization decisions must be scoped to the principal, operation, event type, channel, schema owner, tenant/workspace context, and classification as applicable.
- The controller must not store raw credentials in logs, audit records, or long-lived EventBus state.

### 5.13 `auditSink`

**Type:** `std::shared_ptr<EventAuditSink>`

**Purpose:** Supplies an optional host-owned sink for security and operational audit records.

**Required semantics:**

- A null sink means no external audit sink has been configured; it must not be interpreted as permission to bypass authorization.
- The sink receives structured audit metadata, not an unrestricted copy of the event payload.
- The sink's `Record` operation is `noexcept`; implementations must contain their own failures and must not throw across the EventBus boundary.
- Implementations must be thread-safe because records may be emitted concurrently.
- Audit records should contain the minimum information required for accountability: operation, event identity/type, principal subject, scope, outcome, reason category, timestamp, and classification as appropriate.
- Credentials, private keys, bearer tokens, and confidential payload bytes must never be written to the audit stream.
- The sink must not synchronously re-enter the same EventBus.
- The host owns sink durability, retention, access control, export, and compliance requirements. An in-memory sink must not be described as durable audit storage.

## 6. Validation contract

The configuration validation operation (`Valid()`) is a pure, deterministic, non-mutating check. It must not allocate worker threads, open files, perform network I/O, invoke the bootstrap callback, or modify any field.

At minimum, validation must reject:

- a queue capacity of zero;
- a worker count of zero;
- a negative enqueue timeout;
- a history capacity of zero;
- an unsupported queue-overflow enum value;
- producer authentication required without an access controller;
- subscriber authentication required without an access controller;
- persistent route policies required without a bootstrap callback.

Validation must also preserve the following rules:

- A configured access controller or audit sink is allowed even when the corresponding strict requirement flag is disabled.
- An optional callback is allowed while persistent route policies are disabled, but it is not invoked.
- `validateSchemas = false` does not override mandatory schema/security requirements imposed by other policies.
- Invalid combinations are rejected explicitly; they are never “fixed” by silently weakening security or changing the caller's selected overflow behavior.
- Validation must be safe to call repeatedly and must not depend on runtime state.

The EventBus constructor must validate the complete configuration before performing externally visible startup work. If validation fails, construction fails with a clear configuration error and no workers are running.

## 7. Construction and startup ordering

The intended construction sequence is:

1. Receive the configuration value.
2. Move/copy it into EventBus-owned immutable construction state.
3. Validate all local field values and cross-field requirements.
4. Initialize internal non-threaded components using the validated snapshot.
5. If persistent route policies are required, invoke the bootstrap callback synchronously.
6. Verify the router reports healthy persistent policy state.
7. Mark the EventBus operational.
8. Create the configured worker set.
9. Expose the fully constructed EventBus to its caller.

No worker may observe a partially initialized router, security controller, schema registry, queue, or history component. No publication may be accepted before construction has completed.

If any step fails, construction must unwind every resource already acquired. In particular, partial worker creation must stop and join every worker already created before propagating the failure.

## 8. Immutability and thread-safety

EventBusConfig is a construction-time value. Once passed to EventBus, callers must not expect subsequent changes to their original configuration object to affect the running bus.

The EventBus must use one internally owned configuration snapshot for all runtime decisions. It must not retain references to a caller-owned stack configuration object.

The configuration value itself does not provide synchronization for concurrent mutation. Callers must finish configuring it before construction and must not mutate the same instance concurrently with its copy/move into EventBus.

Shared service objects have their own concurrency contracts:

- `EventAccessController` implementations must support concurrent authentication/authorization calls or serialize them internally.
- `EventAuditSink` implementations must support concurrent `Record` calls.
- Objects captured by `routePolicyBootstrap` must remain valid and safe for the duration of the synchronous callback.

Changing queue capacity, worker count, authentication requirements, or route-policy mode after startup requires a separately specified reconfiguration API with atomic transition semantics. It must not be simulated by mutating a caller-side config object.

## 9. Security and data-classification invariants

Configuration must be interpreted together with the EventContext, schema, router, and access-control contracts.

The following invariants take precedence over permissive configuration choices:

- Confidential and Restricted events require an explicit, valid security and routing decision.
- A caller-supplied source field is provenance metadata, not authentication.
- A registered schema is not an authorization grant.
- Authentication is not authorization.
- Local unregistered-route fallback must never bypass a stricter sensitive/distributed route requirement.
- Disabling ordinary schema validation must not bypass mandatory schema registration, classification, payload bounds, or route checks.
- Audit records must not contain secret credentials or unrestricted payload data.
- Persistent route-policy startup failure must prevent the bus from becoming operational.
- Missing or unhealthy security dependencies must result in denial, not fallback to permissive behavior.

The configuration object must never contain raw secrets. Secret provisioning belongs to the host's credential/security subsystem.

## 10. Delivery, overload, and timeout semantics

The configuration chooses admission behavior, but it does not change the meaning of EventBus delivery guarantees.

- Queue acceptance means work was admitted for asynchronous processing; it does not mean a subscriber callback completed.
- Queue timeout, queue-full rejection, queue closure, and consumer overload are distinct outcomes and should remain distinguishable.
- `DropOldest` is an explicit loss policy and must be observable through metrics and publication outcomes.
- `BlockProducer` must be bounded by `enqueueTimeout` and must not create an unbounded wait during shutdown.
- Worker count controls parallel execution capacity, not callback ordering unless a separate ordering contract guarantees it.
- Durable delivery and outbox semantics are governed by their own persistence contracts. The in-memory queue capacity is not a durable retention limit.
- Configuration must not claim exactly-once delivery. Delivery guarantees are defined by the actual transport, journal, consumer idempotency, and transaction boundaries.

## 11. Recommended configuration profiles

These are policy patterns, not additional built-in enum values.

### 11.1 Local development and ordinary in-process events

Use bounded queues, explicit overload behavior, schema validation enabled, and a modest worker count. Keep strict authentication and persistent routing disabled only when the application boundary is genuinely trusted and event classifications permit it.

### 11.2 Multi-tenant application

Require source metadata, registered schemas, producer and subscriber authentication, and a host-provided access controller. Route rules must enforce tenant/workspace boundaries. Audit security-relevant operations through a thread-safe sink with an explicitly defined retention and access policy.

### 11.3 Sensitive or distributed production events

Require registered schemas, a valid access controller, explicit versioned route rules, and persistent route-policy bootstrap. Bootstrap must bind each required event type to an exact expected policy version before workers start. Failure to load or verify policy state must prevent startup.

### 11.4 High-throughput workloads

Tune queue capacity, worker count, and enqueue timeout from measured arrival rates, callback duration, memory budgets, and acceptable overload behavior. Do not increase capacity as a substitute for fixing slow consumers. Validate the chosen profile with concurrency, stress, and latency tests on representative hardware.

## 12. Usage examples

### 12.1 Conservative local configuration

```cpp
#include <GPlatform/Events/EventBus.hpp>
#include <GPlatform/Events/EventBusConfig.hpp>

using namespace GPlatform::Events;

EventBusConfig config;
config.queue.capacity = 4096;
config.queue.overflow = QueueOverflow::RejectNewest;
config.workerCount = 2;
config.validateSchemas = true;
config.enqueueTimeout = std::chrono::milliseconds{250};

if (!config.Valid()) {
    throw std::invalid_argument("Invalid EventBus configuration");
}

EventBus bus{std::move(config)};
```

### 12.2 Authenticated multi-tenant configuration

```cpp
EventBusConfig config;
config.requireSource = true;
config.requireRegisteredSchemas = true;
config.requireAuthenticatedProducer = true;
config.requireAuthenticatedSubscribers = true;
config.accessController = accessController;
config.auditSink = auditSink;

EventBus bus{std::move(config)};
```

The host must register the required schemas and configure tenant-scoped route rules before publishing. Authentication does not automatically create or authorize those routes.

### 12.3 Persistent route-policy bootstrap

```cpp
EventBusConfig config;
config.requirePersistentRoutePolicies = true;
config.routePolicyBootstrap =
    [policyJournalPath](EventRouter& router, std::string& error) {
        if (!router.EnablePersistence(policyJournalPath, error)) {
            return false;
        }

        return router.BindPersistentPolicy(
            typeid(MySensitiveEvent),
            "my-domain.sensitive-event",
            12,
            error);
    };

EventBus bus{std::move(config)}; // Fails before workers start if bootstrap fails.
```

The example is illustrative: a real deployment must bind every required sensitive/distributed event type, use deployment-controlled expected versions, and protect the journal directory and backups.

## 13. Operational ownership

| Concern | Owner |
|---|---|
| Queue capacity and overflow semantics | EventQueue / EventBus configuration contract |
| Worker creation and shutdown | EventBus core and lifecycle coordinator |
| Schema definitions and registration | Event schema registry and event owners |
| Authentication and authorization decisions | Host-provided EventAccessController |
| Route matching and persistent policy versions | EventRouter |
| Bootstrap inputs, expected versions, journal path | Host application/deployment |
| Audit record delivery | Host-provided EventAuditSink |
| Audit retention, access control, and durability | Host operational infrastructure |
| Event payload retention and durable replay | The owning journal/outbox/DLQ component |
| Runtime diagnostics and metrics | EventBus metrics and diagnostics components |

This separation prevents a configuration struct from becoming a second service locator, policy engine, persistence manager, or runtime orchestrator.

## 14. Required verification

The configuration contract must be verified with behavioral tests, not only compilation tests.

### 14.1 Validation tests

- default configuration is valid;
- zero queue capacity is rejected;
- zero worker count is rejected;
- negative enqueue timeout is rejected;
- zero history capacity is rejected;
- every supported overflow policy is accepted;
- an invalid overflow enum is rejected;
- producer authentication without a controller is rejected;
- subscriber authentication without a controller is rejected;
- persistent route policy mode without a callback is rejected;
- optional controller, sink, or unused callback is accepted;
- repeated validation is deterministic and has no side effects.

### 14.2 Startup and lifecycle tests

- invalid configuration fails before worker creation;
- bootstrap runs exactly once when persistent mode is enabled;
- bootstrap does not run when persistent mode is disabled;
- bootstrap completes before any worker can process work;
- callback returning false prevents construction;
- callback throwing a standard or unknown exception prevents construction;
- unhealthy router persistence prevents construction;
- partial worker creation failure joins already-created workers;
- no partially initialized EventBus becomes observable.

### 14.3 Security-policy tests

- required producer authentication rejects missing/invalid credentials;
- required subscriber authentication rejects unauthorized subscriptions;
- authentication success without an authenticated principal is rejected;
- authorization denial remains denial even for authenticated principals;
- source requirement rejects missing source metadata;
- registered-schema requirement rejects unregistered event types;
- sensitive events cannot bypass explicit route policy through local fallback;
- audit output excludes credentials and event payload bytes.

### 14.4 Concurrency and overload tests

- concurrent producers respect the configured queue capacity;
- each overflow policy has its documented observable result;
- blocking admission respects the timeout and terminates during shutdown;
- concurrent access-controller calls are safe under the documented implementation contract;
- concurrent audit records are not lost or corrupted by the sink implementation;
- configuration snapshot behavior is unaffected by later changes to the caller's original object.

### 14.5 Integration and compatibility tests

- public include path works from an installed package;
- the exported CMake target supplies required include and link dependencies;
- representative local, authenticated, and persistent-policy configurations work end to end;
- changing a default or field semantic triggers a reviewed compatibility update;
- documentation examples compile against the public API.

## 15. Compatibility and evolution rules

EventBusConfig is a public source-level contract. Changes to field names, types, defaults, validation behavior, or startup ordering can alter consumer behavior even when they do not change the binary layout of another component.

Any change must:

1. identify whether it is source-, behavior-, or ABI-breaking;
2. preserve safe defaults and fail-closed security behavior;
3. update this document and public API references;
4. add or update tests for both accepted and rejected configurations;
5. update examples and deployment guidance;
6. document migration steps when an existing configuration becomes invalid or changes meaning.

New configuration fields must have one clear owner, one unambiguous semantic, a justified default, explicit validation, and tests. Avoid boolean combinations that create contradictory or unknowable policy states. If a policy needs a richer state machine, model it with a dedicated type rather than adding loosely related flags.

## 16. Definition of done

EventBusConfig is complete as a production contract when:

- every field has a stable meaning, safe default, and documented interaction with other fields;
- invalid configurations are rejected before startup side effects;
- startup ordering guarantees that required security and persistent routing policy are ready before workers run;
- the running EventBus uses an immutable configuration snapshot;
- shared dependencies have explicit lifetime and concurrency expectations;
- overload and timeout behavior is bounded and observable;
- sensitive data cannot bypass mandatory schema, authorization, or route-policy checks;
- tests cover validation, startup failure, security, concurrency, overload, and installed-package consumption;
- examples describe real behavior and do not promise guarantees the implementation cannot provide.

**Core principle:** EventBusConfig declares the policy under which an EventBus instance is allowed to exist and operate. It must make unsafe or incomplete startup impossible, while leaving execution, routing, security decisions, persistence, and auditing with the components that actually own those responsibilities.
