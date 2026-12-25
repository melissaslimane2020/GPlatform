# DistributedGateway — Internal Routing Boundary and Policy Evaluation Contract

> **Document type:** Normative engineering contract  
> **Owning system:** Level 1 Foundation / EventBus  
> **Component:** `GPlatform::Events::Detail::DistributedGateway`  
> **Header documented:** `include/GPlatform/Events/detail/DistributedGateway.hpp`  
> **Implementation boundary:** `EventBusCore::State`  
> **Language baseline:** C++20  
> **Audience:** EventBus maintainers, runtime integrators, security reviewers, and test authors

This document defines what `DistributedGateway` is required to be as an architectural component. It describes the intended responsibilities, invariants, integration rules, failure semantics, and acceptance criteria. It is a target contract, not a declaration that every guarantee below is already implemented or verified.

---

## 1. Architectural identity

`DistributedGateway` is the internal routing-policy boundary owned by the EventBus runtime. It gives the EventBus core one cohesive place through which an event's routing eligibility is evaluated before that event is admitted to a delivery path.

The word **Gateway** refers to this internal policy boundary. It does **not** mean a network gateway, TCP listener, socket acceptor, cluster gateway, service-discovery agent, or remote connection manager.

The component is deliberately narrow:

- It delegates route-rule storage, versioning, persistence, matching, and policy explanation to one owned `EventRouter`.
- It exposes a stable internal evaluation operation to EventBus algorithms.
- It preserves one authoritative routing-policy state for local, asynchronous, durable, and distributed event paths.
- It keeps routing decisions separate from transport, serialization, authentication, authorization, subscription selection, and callback execution.
- It prevents the EventBus core from growing multiple independent route-policy implementations.

It is an implementation detail of EventBus. Application code must use the supported `GPlatform::Events::EventBus` facade and its documented routing-configuration surface. Application code must not construct, own, or depend on `Detail::DistributedGateway` directly.

## 2. Mission and required outcomes

For every event path that is subject to EventBus routing policy, the gateway must provide a deterministic, explainable decision based on:

1. The stable C++ event type identity.
2. The event's validated `EventContext`.
3. Whether the operation requires an explicit route.
4. The registered schema field set, when field-level policy is requested.
5. The active route-policy version and health state maintained by `EventRouter`.

The decision must answer whether the event is eligible to proceed under the active route policy. It must preserve the selected policy version and a bounded, non-secret explanation of the result.

The gateway must not silently turn a denied decision into an allowed decision. In particular, missing policy, unhealthy persistent policy state, tenant-scope mismatch, schema-field mismatch, and ambiguous policy outcomes must remain denials whenever the applicable policy requires explicit routing.

The gateway is not the final authorization authority. A successful route decision means only that the route policy permits the event to proceed to the next validation or authorization stage. It does not authenticate a producer, authorize a principal, authorize a subscriber, prove remote peer identity, or establish that a transport is secure.

## 3. Ownership and dependency boundaries

### 3.1 Single authoritative router

Each EventBus runtime state owns exactly one `DistributedGateway`, and that gateway owns exactly one `EventRouter`.

The ownership graph is:

```text
GPlatform::Events::EventBus
          |
          v
       EventBusCore
          |
          v
   EventBusCore::State
          |
          v
  DistributedGateway
          |
          v
      EventRouter
          |
          +--> route rules and active versions
          +--> persistent route-policy journal
          +--> policy audit history
          +--> synchronized policy evaluation
```

No second router, copied policy table, independent active-version map, or shadow cache may be introduced in `EventBusCore` or in another helper. A reference exposed to the containing state is a non-owning alias to the gateway's router. It must never become a second owner.

The gateway owns the router's lifetime. The router owns its own synchronization and policy storage. The gateway must not duplicate the router's mutex, journal, audit history, or route-rule state.

### 3.2 Responsibilities retained by other components

| Concern | Authoritative owner | Gateway relationship |
|---|---|---|
| Route rules, matching, specificity, active versions | `EventRouter` | Delegates evaluation |
| Persistent route-policy journal and policy audit | `EventRouter` / `EventJournal` | Preserves fail-closed decisions |
| Event identity and metadata | `EventContext`, schema registry | Reads validated inputs |
| Schema definitions and compatibility | `EventSchemaRegistry` | Receives schema field names and version context |
| Producer authentication and authorization | `EventAccessController` | Does not replace or bypass it |
| Subscriber authorization and admission | Subscription/delivery pipeline | Does not select or admit subscribers |
| Queue capacity and overflow | `EventQueue` | Does not enqueue work |
| Durable publication and retry | Outbox and durable-delivery components | Does not persist event payloads or schedule retries |
| Serialization and frame validation | Serializer and distributed protocol | Does not encode or decode payloads |
| Network transport and peer sessions | Distributed transport / ingress owner | Does not open sockets or accept connections |
| EventBus shutdown | `LifecycleCoordinator` and `EventBusCore` | Has no independent shutdown policy |

This separation is mandatory. A routing helper must not become a second EventBus, a second authorization system, or a transport coordinator.

### 3.3 Dependency direction

The dependency direction must remain one-way:

- `DistributedGateway` depends on the EventBus routing contract represented by `EventRouter`.
- `EventRouter` must not depend on `DistributedGateway`.
- Transport, peer-state, TCP, OpenSSL, and outbox implementations must not be dependencies of this header.
- The public EventBus facade must not expose the gateway's concrete type.

The header must remain small and cheap to include. It must include the declarations it directly needs and must not pull in distributed transport implementations, OpenSSL implementation headers, platform socket headers, or unrelated EventBus internals.

## 4. Intended internal interface

The gateway should present a narrow, explicit interface rather than an unconstrained forwarding surface. The canonical evaluation operation should express the same inputs and result as the underlying route-policy contract:

```cpp
EventRouteDecision Explain(
    std::type_index eventType,
    const EventContext& context,
    bool requireExplicit = false,
    const std::vector<std::string>& schemaFields = {},
    bool checkFields = false
) const;
```

The exact declaration must stay aligned with `EventRouter::Explain`. It must not reinterpret the meaning of any argument, weaken strictness, discard the active rule version, or rewrite a denial as success.

The gateway should expose only the minimum internal policy-administration bridge needed by the EventBus bootstrap and supported facade integration. If an `EventRouter&` access path is retained for the existing bootstrap callback or compatibility facade, it must be clearly named and documented as an access to the single owned router, not as a second routing engine.

Recommended design properties:

- The gateway is a `final` internal class or an equivalently non-extensible implementation type.
- The owned router is private.
- Evaluation is `const`.
- Evaluation returns `EventRouteDecision` by value.
- No caller-owned string view, span, pointer, or temporary container is retained after the call.
- The gateway does not expose mutable references to internal rule containers.
- The gateway does not add a second cache or a second lock around the router's policy state.
- No user callback is invoked during route evaluation.
- No network or filesystem I/O is performed by the gateway evaluation operation.

Any change to this interface must be coordinated with `EventBusCore::State`, the EventBus configuration/bootstrap callback, the public facade's routing accessors, and the routing contract tests.

## 5. Routing decision semantics

### 5.1 Decision result

The result is the `EventRouteDecision` produced by the authoritative router. Its semantic fields are:

| Field | Required meaning |
|---|---|
| `allowed` | Whether the event satisfies the applicable route policy |
| `ruleVersion` | The active policy version that produced the decision, or the documented sentinel when no active rule applies |
| `reason` | A concise, stable-enough diagnostic explanation that does not disclose secrets or sensitive payload data |

The decision must be internally consistent: the allow/deny value, active version, and explanation must refer to the same policy evaluation. The gateway must not combine values read from different policy versions.

A denial is an ordinary policy outcome, not an exceptional control-flow shortcut. EventBus callers must translate it into the appropriate `EventResult` or operation-specific rejection without proceeding to queue admission, durable write, remote send, or subscriber callback execution.

### 5.2 Explicit and default-deny routing

When explicit routing is required, an event must match a valid active rule. An unregistered event type, absent route, missing tenant scope, missing persistent bootstrap, or unhealthy persistent route-policy journal must not be accepted through a permissive local fallback.

Sensitive classifications must always receive the strict policy treatment required by `EventRouter`. A local convenience fallback must never override the explicit-routing requirement for confidential or restricted events.

Legacy channel-only routes may be used only where the EventRouter contract permits them. They must not be treated as equivalent to versioned, tenant-scoped rules for distributed or sensitive delivery.

### 5.3 Scope matching

The gateway must preserve the router's scope semantics for:

- Channel.
- Tenant identity.
- Workspace identity.
- Project identity.
- Partition prefix.
- Minimum and maximum schema version.
- Active policy version.
- Allowed schema fields.

A missing optional scope in a rule may act as a wildcard only where the underlying router contract explicitly defines it. For strict/sensitive routing, a wildcard must not weaken required tenant isolation.

The gateway must not infer tenant, workspace, project, partition, or producer identity from a socket address, thread, process, file path, or untrusted remote claim. Those values must arrive through the validated EventBus context and trusted integration boundary.

### 5.4 Rule specificity and field filtering

When several rules match, the router's deterministic specificity and tie-handling rules are authoritative. The gateway must not select the first rule encountered, depend on unordered-container iteration order, or introduce a different precedence algorithm.

When schema-field checking is requested:

- The field list must come from the registered schema descriptor, not from untrusted event payload text.
- Every field required by the schema must satisfy the active rule's allow-list policy.
- A missing allow-list must not be interpreted as unrestricted access when field checking is mandatory.
- Equally specific conflicting rules must resolve according to the router's deny-safe contract.
- The gateway must preserve the router's reason for a field-policy denial.

### 5.5 Versioning and persistence

The gateway must use the active policy version, never a stale or speculative version. It must preserve the router's monotonic versioning, explicit rollback, bootstrap, and audit semantics.

When persistent route policies are required:

1. The EventBus configuration must provide the required bootstrap operation.
2. The gateway's owned router must be initialized and restored before EventBus begins accepting work.
3. Required event-type bindings and expected policy versions must be validated during bootstrap.
4. An absent, mismatched, corrupt, or unhealthy policy journal must prevent startup or produce the router's documented fail-closed state.
5. A failed durable policy commit must never be treated as a successful activation.
6. Rollback must remain explicit, version-checked, and auditable.

The gateway must not create a second journal, persist a duplicate policy snapshot, silently repair policy history, or invent a fallback policy after a persistence failure.

## 6. Integration with EventBus delivery paths

All route-sensitive paths must consult the same gateway-owned router. This is a consistency requirement, not merely a code-style preference.

### 6.1 Synchronous publication

Before subscriber callbacks are invoked, the dispatch path must evaluate the event type and context against the active route policy. A denied event must not reach middleware stages or subscriber callbacks that are downstream of the route gate.

The route decision must use the final validated context and schema metadata for that publication attempt.

### 6.2 Asynchronous publication

Routing must be checked before queue admission and before reserving per-consumer asynchronous capacity. A denied event must not consume queue capacity, create a pending task, or leave a consumer-budget reservation behind.

The worker must not re-evaluate a different policy accidentally by consulting a second router. If policy changes between enqueue and execution, the EventBus contract must define whether the accepted task uses admission-time policy or execution-time policy. The implementation must apply one documented rule consistently and test the race. Security-sensitive delivery must not gain permission from a stale permissive decision.

### 6.3 Durable publication

The route decision must occur before the event is committed to the durable outbox. A denied event must not be persisted as an accepted outbound event and must not be scheduled for retry.

A later retry must not bypass the route-policy and authorization rules that apply to the retry operation. Durable delivery's own idempotency, outbox, and retry semantics remain owned by their respective components.

### 6.4 Distributed publication

The route decision must be complete before serialization, durable sequence reservation, transport send, or any other externally observable publication side effect that assumes the event is eligible for distribution.

The gateway does not validate frame bytes, peer sequence numbers, transport deadlines, cryptographic proofs, or remote acknowledgement state. Those checks belong to the distributed protocol, node, security provider, peer-state store, and transport owners.

### 6.5 Distributed receive

A received frame must pass transport, frame-bound, authentication, authorization, integrity, replay/sequence, deserialization, schema, and route-policy checks at their designated boundaries before local application delivery is committed.

The gateway's role is only the route-policy decision. It must not treat a valid TCP frame or a successfully decrypted envelope as automatically routable.

### 6.6 Consistency across paths

No path may use a permissive route decision while another uses strict evaluation for the same policy requirement. Shared policy state must not be copied into a separate distributed-only router.

When a policy changes, all publication paths must observe the authoritative active version according to the router's synchronization contract.

## 7. Lifecycle and initialization

The gateway is a member of `EventBusCore::State`; its lifetime is bounded by that state.

Required lifecycle order:

1. Construct the EventBus state and its single gateway/router owner.
2. Validate EventBus configuration.
3. Restore and bootstrap persistent route policy when required.
4. Verify policy health and all required bindings.
5. Only then transition the EventBus to its accepting/running state and start dispatch workers.

A failed bootstrap must not leave workers running against a partially initialized policy store.

The gateway must not start threads, create timers, own a background worker, or independently transition the EventBus lifecycle. It has no separate start/stop protocol.

During shutdown, the gateway must remain alive while any operation can still evaluate a route. The containing state must not destroy it while a publication, worker, retry callback, or bootstrap-dependent operation can still access its router.

Repeated EventBus shutdown must not require repeated gateway teardown. The gateway has no independent close operation.

## 8. Thread safety and concurrency

The EventBus may evaluate route policy concurrently from publisher threads, asynchronous workers, durable delivery paths, and distributed receive paths. The gateway must therefore be safe for concurrent calls.

The router is the authority for synchronization. The gateway must not introduce an outer lock that serializes all route evaluations unless a separately documented invariant proves it necessary.

Required concurrency rules:

- Concurrent evaluations must observe a valid policy state and return self-consistent decisions.
- Policy mutation and evaluation must follow the router's synchronization contract.
- A decision must not expose references into mutable router storage.
- The gateway must not hold a policy lock while invoking middleware, access controllers, serializers, transports, callbacks, audit sinks, or application code.
- No lock-order cycle may be introduced between the gateway, EventBus state, subscription registry, queue, outbox, or lifecycle coordinator.
- Runtime policy updates must be atomic from the perspective of evaluation: a caller sees the prior complete policy or the new complete policy, never a partially installed rule set.
- Startup bootstrap must finish before worker concurrency begins when persistent policy is required.

Atomic counters, queue locks, or transport locks are not substitutes for route-policy synchronization.

## 9. Failure handling and fail-closed behavior

The gateway must preserve a clear distinction between a policy denial and an infrastructure failure.

Examples of policy denials include:

- No route is registered.
- The event does not match the active channel or scope.
- The tenant or project does not satisfy the rule.
- The schema version is outside the allowed range.
- One or more schema fields are not permitted.
- A strict route requires a policy binding that is absent.

Examples of policy-state failures include:

- Persistent policy bootstrap failed.
- The route-policy journal is unhealthy.
- The required active version is unavailable.
- A durable policy activation did not commit.

The gateway must not catch an error and silently return `allowed = true`. It must not hide a policy-state failure behind a local fallback. It must preserve a useful reason where the underlying router provides one.

The gateway should not throw for an ordinary denied route. Its normal evaluation contract is a value result. Allocation failures and other exceptional runtime failures may still propagate according to the surrounding EventBus exception boundary; they must not be converted into permission.

Callers must not interpret a non-empty reason as the only indicator of failure or an empty reason as proof of success. The authoritative decision field is `allowed`.

## 10. Security and privacy requirements

Routing is one layer in a defense-in-depth policy pipeline.

The gateway must:

- Preserve default-deny behavior for strict and sensitive routing.
- Preserve tenant/workspace/project isolation and field-level restrictions.
- Never trust routing metadata supplied solely by an unauthenticated remote peer.
- Avoid logging payloads, authentication proofs, keys, tokens, or raw sensitive metadata.
- Avoid returning internal journal paths, filesystem details, cryptographic material, or private payload values in route explanations.
- Keep policy failure distinct from successful routing.
- Never bypass `EventAccessController` authentication or authorization.
- Never imply that a route match authenticates a peer or protects a network connection.

A successful route decision is necessary where routing policy applies, but it is not sufficient for secure delivery. Producer authentication, subscriber authorization, remote peer authentication, frame protection, transport security, and audit requirements remain independently enforced by their owners.

## 11. Diagnostics, audit, and observability

The gateway should expose no independent mutable metrics store. EventBus-level metrics and the router's policy audit history remain authoritative.

Useful bounded measurements include:

- Route evaluations.
- Allowed and denied decisions.
- Denials grouped by bounded reason category.
- Policy version used for a decision.
- Evaluation latency.
- Policy-state failures.

Metric dimensions must not use unbounded event payload values, arbitrary peer names, tenant IDs, project IDs, or user-controlled strings as default labels. If high-cardinality identity is required for a security investigation, it belongs in a properly protected audit record with an explicit retention and access policy.

Policy commits and rollbacks must remain auditable through the router's persistent audit mechanism. A normal route evaluation must not append a durable journal record for every event unless a separately specified audit requirement explicitly demands that cost.

Diagnostics must be useful without leaking confidential context. The gateway must not log the event payload or turn the route explanation into a data-exfiltration channel.

## 12. Performance and resource discipline

Route evaluation is on latency-sensitive publication paths. The gateway must remain a thin boundary around the router.

Required properties:

- No network I/O.
- No payload serialization or deserialization.
- No queue wait.
- No thread creation.
- No unbounded allocation based on event-controlled sizes.
- No repeated construction of schema descriptors inside the gateway.
- No duplicate copies of route tables or persistent policy state.
- No lock held while application code runs.

The caller should provide an already available schema field list when field checks are required. The gateway must not discover schema metadata by parsing payload bytes.

Caching is not a default responsibility. If profiling later justifies a cache, it must be keyed by every policy-relevant input and the active policy version, have bounded memory and invalidation semantics, preserve deny-safe behavior, and be tested against concurrent policy commits and rollbacks. A cache must never outlive or disagree with the authoritative router.

## 13. Build, include, and packaging contract

The header is C++20 and header-only unless a future implementation decision explicitly introduces a compiled source file.

The EventBus build target is the owner of this internal implementation. Consumers must link the owning EventBus target rather than compile or copy the gateway into another library.

The documented direct dependency is `../EventRouter.hpp`. The header should include standard-library declarations only when they are directly needed by its public declarations. It must not include the TCP transport, OpenSSL provider, socket implementation, peer-state journal, or application-layer systems.

The public include root remains `GPlatform/Events`. The supported public entry point remains the EventBus facade, not `GPlatform/Events/detail/DistributedGateway.hpp`.

The repository may physically install headers beneath the EventBus include tree, but the presence of a `detail` header in an installed tree does not make it a supported public API. Packaging policy should keep internal detail headers out of the supported consumer surface where practical, or explicitly mark them as unsupported implementation headers. No consumer compatibility promise should be made for this class.

Any interface or include change must be checked against:

- `EventBusCore.hpp` ownership and state initialization.
- `EventBusConfig::routePolicyBootstrap`.
- The public EventBus routing-configuration surface.
- EventBus package installation and exported include paths.
- Standalone header compilation and public facade compatibility.

## 14. Testing and verification contract

Tests must verify the gateway through both its internal contract and observable EventBus behavior. The presence of a test source is not evidence that it has been built or run.

### 14.1 Interface and ownership

- The internal header compiles in a minimal C++20 translation unit.
- The public EventBus facade remains usable without consumers including the detail header.
- Exactly one router is owned by each EventBus state.
- Any state reference is non-owning and refers to that exact router.
- The gateway cannot be copied or moved in a way that creates ambiguous router ownership.
- No transport or platform-specific implementation dependency leaks into the header.

### 14.2 Routing semantics

- Explicit route match and non-match.
- Default-deny for an unregistered event type.
- Local fallback does not override strict/sensitive routing.
- Tenant, workspace, project, partition-prefix, channel, and schema-version matching.
- Allowed-field success and denied-field failure.
- Most-specific rule precedence.
- Equally specific conflicting rule behavior.
- Active policy version reported accurately.
- No route decision succeeds against an unhealthy persistent policy state.

### 14.3 Integration paths

- Synchronous publish is denied before subscriber callback execution.
- Asynchronous publish is denied before queue admission and budget reservation.
- Durable publish is denied before outbox commit.
- Distributed publish is denied before serialization/transport side effects.
- Distributed receive is denied before application delivery commit.
- All paths observe the same authoritative router and active policy.
- Public facade routing configuration continues to affect gateway decisions.

### 14.4 Persistence and lifecycle

- Persistent policy bootstrap completes before workers start.
- Missing bootstrap is rejected when persistent policy is required.
- Active-version mismatch prevents successful startup.
- Journal corruption or failed commit remains fail-closed.
- Explicit rollback is version-checked and audited.
- A failed bootstrap leaves no worker or background task alive.
- EventBus shutdown cannot destroy the router while an evaluation is in flight.

### 14.5 Concurrency and robustness

- Concurrent route evaluations during stable policy state.
- Concurrent evaluation while a complete policy version is activated.
- Concurrent evaluation during explicit rollback.
- No partial policy visibility.
- No deadlock between route evaluation and EventBus lifecycle operations.
- No user callback is invoked while router synchronization is held.
- Repeated stress runs and ThreadSanitizer coverage where supported.

### 14.6 Test ownership

The tests belong to Level 1 EventBus. The existing routing-contract suite is the natural home for policy semantics and EventBus integration. Distributed tests remain responsible for transport, envelope, peer-state, and distributed delivery behavior. Gateway-specific tests must not duplicate the entire distributed-node test suite.

Verification reports must distinguish compile, unit, integration, stress, sanitizer, and platform results. A test that was not run must be reported as not run; no result may be inferred from source inspection.

## 15. Acceptance criteria

The gateway is acceptable only when all of the following are true:

1. One gateway owns one authoritative router per EventBus state.
2. Route evaluation is explicit, const, deterministic, and returns the authoritative decision.
3. All route-sensitive EventBus paths use the same policy state.
4. Strict and sensitive paths fail closed.
5. Persistent policy bootstrap precedes worker startup.
6. Policy versions, rollback, and audit history remain owned by EventRouter.
7. The gateway performs no transport, persistence, serialization, or callback work of its own.
8. Concurrent evaluation and policy updates obey the documented synchronization contract.
9. The public EventBus API remains the only supported application integration boundary.
10. Contract tests cover routing semantics, integration order, lifecycle, and concurrency.
11. Build and test results are reported from actual executions, not inferred from documentation or source presence.

A failure in any security, ownership, lifecycle, or policy-consistency criterion blocks acceptance. Performance improvements must never weaken these correctness conditions.

## 16. Explicit non-goals

`DistributedGateway` must not become any of the following:

- A TCP listener, TCP server, socket acceptor, or connection pool.
- A remote peer registry or service-discovery subsystem.
- A cluster membership, consensus, leader-election, or replication coordinator.
- A serializer, envelope builder, frame parser, or cryptographic provider.
- A producer or subscriber authentication/authorization engine.
- A message broker, queue, scheduler, retry worker, or durable outbox.
- A subscription registry or callback dispatcher.
- A second owner of route rules or persistent policy history.
- A public application-facing EventBus API.

Inbound TCP sessions, where required, remain the responsibility of a separately owned ingress service and per-connection transport adapters. A process using only the EventBus distributed TCP client transport must not be described as a TCP server.

## 17. Change-control rules

Changes to this component require a focused review of:

- Whether the new responsibility belongs to the gateway or to an existing owner.
- Whether one authoritative router is still maintained.
- Whether every EventBus publication path applies the same policy.
- Whether strict/sensitive behavior remains deny-safe.
- Whether bootstrap and shutdown ordering remain valid.
- Whether new state introduces lock ordering, lifetime, or cache invalidation risks.
- Whether public API or package compatibility changes are actually necessary.
- Whether tests cover both the new behavior and the relevant regression boundary.

Do not add a feature to this gateway merely because it is convenient to reach from `EventBusCore`. The component's value comes from preserving a narrow, coherent routing boundary, not from accumulating unrelated distributed-runtime responsibilities.

---

## 18. Repository relationship map

| Path | Relationship |
|---|---|
| `include/GPlatform/Events/detail/DistributedGateway.hpp` | This component's internal header |
| `include/GPlatform/Events/detail/EventBusCore.hpp` | Owns the gateway through `EventBusCore::State` and integrates route evaluation |
| `include/GPlatform/Events/detail/README.md` | Documents internal ownership boundaries |
| `include/GPlatform/Events/EventRouter.hpp` | Authoritative route rules, matching, policy versions, persistence, and explanations |
| `include/GPlatform/Events/EventBusConfig.hpp` | Defines persistent route-policy bootstrap configuration |
| `include/GPlatform/Events/EventContext.hpp` | Supplies event scope and classification metadata |
| `include/GPlatform/Events/EventSchemaRegistry.hpp` | Supplies schema identity, version, and field metadata |
| `include/GPlatform/Events/EventSecurity.hpp` | Defines producer/subscriber access-control boundary |
| `include/GPlatform/Events/Distributed/DistributedEventNode.hpp` | Owns distributed peer send/receive protocol behavior, not route-policy ownership |
| `include/GPlatform/Events/Distributed/DistributedEventTransport.hpp` | Defines the transport abstraction |
| `DISTRIBUTED_TRANSPORT.md` | Defines the client-only TCP boundary and separate ingress topology |
| `tests/EventRoutingContractTests.cpp` | Primary route-policy and EventBus routing contract coverage |
| `tests/DistributedEventTests.cpp` | Distributed node, envelope, sequence, and EventBus integration coverage |
| `CMakeLists.txt` | Owns the EventBus target, C++20 baseline, include installation, and test options |

The relationship map is an architectural guide, not a claim that every listed file directly includes or calls the gateway.

## 19. Final engineering principle

`DistributedGateway` must remain the single, thin, internal boundary between EventBus delivery algorithms and the authoritative route-policy engine. It decides whether a delivery path is permitted to proceed; it does not perform the delivery.

One router, one policy truth, one explainable decision, and no bypass around the security and lifecycle owners are the governing invariants.
