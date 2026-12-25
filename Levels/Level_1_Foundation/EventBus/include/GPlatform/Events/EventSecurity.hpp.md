# EventSecurity.hpp — Security Contracts for the EventBus

## 1. Purpose and design position

`EventSecurity.hpp` defines the application-level security vocabulary and extension points for the Level 1 EventBus. It is the contract between the EventBus runtime and host-supplied identity, authentication, authorization, and audit implementations.

The header is deliberately policy-oriented. It must not implement a particular identity provider, credential format, tenant directory, database, secret vault, network protocol, or cryptographic primitive. Those belong to host integrations or to the separate distributed-transport security layer. The EventBus owns the points at which security decisions are required and the immutable event context supplied to those decisions; the host owns the trust source and policy.

The security model has four independent responsibilities:

1. **Authentication:** establish which principal is making a request and whether the presented credential is valid.
2. **Authorization:** decide whether that authenticated principal may perform one exact operation against one exact event and scope.
3. **Classification enforcement:** preserve the event's data-classification boundary through publication, subscription, delivery, replay, deletion, and diagnostics.
4. **Auditability:** emit a privacy-aware record of security-relevant decisions and administrative actions without recording credentials or event payloads.

Authentication is not authorization. A successfully authenticated identity receives no implicit permission. A missing policy, missing identity, malformed request, policy exception, or indeterminate decision must never be interpreted as permission.

## 2. Ownership and dependency boundaries

### 2.1 EventBus responsibilities

The EventBus is responsible for:

- invoking authentication at the trusted ingress points that require it;
- invoking authorization for the operation being attempted, using the resolved event type, schema owner, channel, and complete scope context;
- enforcing the result before the protected side effect occurs;
- enforcing schema consumer allowlists and route-policy restrictions in addition to access-controller decisions;
- preventing a caller-provided `authenticated` flag from being treated as proof unless the configured trusted authentication flow established it;
- ensuring that credentials do not enter event payloads, durable event records, histories, metrics, logs, callbacks unrelated to authentication, or audit records;
- applying classification-aware audit redaction before handing records to a sink;
- returning a deterministic unauthorized/failure result when the required security service is absent or rejects a request.

### 2.2 Host responsibilities

The host application and its configured providers are responsible for:

- acquiring credentials from a trusted source and protecting them in memory and at rest;
- validating credentials against the authoritative identity system;
- assigning stable principal subjects and trusted tenant/workspace identity claims;
- implementing role-, attribute-, resource-, tenant-, workspace-, project-, channel-, event-type-, schema-owner-, and operation-level policy as required by the deployment;
- maintaining policy configuration, key material, identity lifecycle, revocation, and administrative approvals;
- configuring a durable audit sink and protecting its journal, backups, retention, and query access;
- provisioning TLS/mTLS or other network-boundary controls where transport identity or metadata confidentiality is required.

### 2.3 Separate distributed security boundary

`GPlatform::Events::Distributed::SecurityProvider` and `OpenSslSecurityProvider` protect peer-to-peer frames, peer identities, topic permissions, proof freshness, encryption, and replay at the transport/frame boundary. They do not replace `EventAccessController`.

A distributed message must pass both relevant layers:

- transport security establishes and protects the remote peer/frame;
- EventBus application security authorizes the producer, consumer, event type, schema owner, and application scope.

A trusted network peer is not automatically authorized to publish every event or deliver every event to every consumer.

## 3. Public contract

The public types in this header form one cohesive API:

| Type | Responsibility |
|---|---|
| `EventOperation` | Stable vocabulary for the protected action being requested. |
| `EventPrincipal` | Identity claims and short-lived authentication material presented to the provider. |
| `EventAuthorizationRequest` | Complete operation/resource/scope context required for an authorization decision. |
| `EventAccessController` | Host-supplied authentication and authorization policy boundary. |
| `EventAuditRecord` | Payload-free, classification-labelled security/audit metadata. |
| `EventAuditSink` | Non-throwing delivery boundary for audit records. |

These types are value-oriented and should remain independent of EventBus worker implementation details. Public field and enum changes are API changes and must preserve source compatibility where practical.

## 4. EventOperation semantics

Each operation has one precise meaning. Implementations must not collapse different operations into a single broad permission.

| Operation | Meaning | Required authorization target |
|---|---|---|
| `Publish` | Introduce a new event into the bus, including durable and distributed publication. | Producer, event type, schema owner, channel, classification, and full event scope. |
| `Subscribe` | Register a consumer interest in an event type and scope. | Consumer, event type, schema owner, requested channel and tenant/workspace/project scope. |
| `Deliver` | Deliver one event instance to one matching subscription. | Consumer, concrete event identity/type, schema owner, classification, and event scope. |
| `Replay` | Read or re-deliver retained history, durable events, or audit information. | Requester, selected records, requested range/filter, and every applicable scope boundary. |
| `Delete` | Perform a request-driven deletion or purge operation where the schema and retention policy permit it. | Requester, exact event/record, schema deletion policy, and scope. |
| `Manage` | Change security-sensitive configuration or perform privileged administrative operations. | Administrator, exact resource, requested change, and approval context. |

An implementation must authorize the narrowest resource possible. A permission to subscribe to a type does not imply permission to receive every event of that type. A permission to replay one tenant's events does not imply cross-tenant replay. A permission to delete one event does not imply permission to purge a journal or change retention policy.

Operations that do not apply to a particular runtime path must not be fabricated merely to satisfy an audit count. Conversely, every actual protected action must map to the correct operation and be audited according to deployment policy.

## 5. Principal identity and credential lifecycle

### 5.1 Trusted identity

A principal identifies an actor, not merely a display name. Its subject must be stable within the host's identity domain and must not be derived from untrusted event metadata.

Tenant and workspace claims are security attributes. They must originate from authenticated identity claims or a trusted server-side mapping. A caller must not gain access by copying a tenant/workspace value into `EventContext`.

The principal's identity scope and the event's scope must be compared explicitly. Empty scope values must have a documented meaning in the host policy; they must never silently mean unrestricted access.

### 5.2 Credential handling

The credential byte vector represents opaque, transient authentication input. It is not an event payload, identity claim, audit field, or reusable application data field.

A production provider must:

- accept only the credential representation documented by its integration;
- validate bounds and encoding before parsing;
- avoid copying secret material unnecessarily;
- clear or overwrite transient credential bytes as soon as authentication no longer needs them;
- avoid placing credentials in error messages, exceptions, logs, metrics, traces, crash diagnostics, or audit records;
- reject expired, revoked, malformed, replayed, or otherwise invalid credentials;
- avoid treating an empty credential as valid unless the configured authentication mechanism explicitly defines a secure credential-less identity model.

Secrets must be provisioned through a protected host mechanism. They must never be hard-coded, committed to the repository, embedded in test fixtures intended for production, or persisted in EventBus journals.

### 5.3 Authenticated state

The `authenticated` member is a result of a trusted authentication decision, not a caller-controlled authorization shortcut. The EventBus must only rely on it after the configured controller has authenticated the principal in the current trusted request flow.

A principal object received from an external caller with `authenticated == true` is not self-authenticating. The controller must independently validate it or the EventBus must reject the request under the configured authentication requirements.

Authentication must not broaden the principal's tenant/workspace/project claims. If the identity provider returns claims that conflict with request context, authorization must deny the request.

## 6. Authentication contract

`EventAccessController::Authenticate` establishes the principal's identity.

A conforming implementation must:

1. validate the presented credential against the authoritative identity source;
2. validate credential validity interval, revocation state, issuer/audience or equivalent binding, and required proof-of-possession where applicable;
3. establish the canonical subject and trusted scope claims;
4. set authenticated state only after successful validation;
5. return `false` for invalid, expired, revoked, malformed, replayed, or unverifiable credentials;
6. provide a bounded, non-secret diagnostic reason on failure;
7. avoid changing identity claims on a failed authentication attempt.

Authentication failure must stop the protected operation before publication, subscription registration, delivery, replay, or deletion proceeds. The runtime must not retry with a weaker policy or silently downgrade to anonymous access.

The method is `const` because the controller's public policy interface is logically read-only. Implementations may use internally synchronized caches, revocation snapshots, or telemetry, but must be safe for concurrent calls from publisher, subscriber, delivery, replay, and maintenance threads.

## 7. Authorization contract

`EventAccessController::Authorize` decides whether the supplied principal may perform the exact requested operation.

### 7.1 Required decision inputs

A complete authorization decision should consider, when applicable:

- operation;
- authenticated subject and trusted identity attributes;
- event type and schema owner;
- channel and source;
- data classification;
- tenant, workspace, project, and partition scope;
- consumer identity and schema consumer allowlist;
- event identity and sequence for instance-specific operations;
- retention/deletion policy for delete operations;
- requested audit filter/range for audit replay;
- policy version, revocation state, and administrative approval context.

The request's `EventContext` is the authoritative event metadata snapshot supplied by the EventBus for that decision. Providers must not assume that any individual field is present unless the operation contract requires it. Missing mandatory fields result in denial.

### 7.2 Deny-by-default rules

Authorization must deny when:

- the principal is not authenticated where authentication is required;
- the principal's scope conflicts with the event's scope;
- the schema owner is unknown or does not match the registered schema;
- the event classification exceeds the principal's clearance;
- the requested consumer is not allowed by the schema;
- the operation is not explicitly granted;
- the policy source is unavailable, stale beyond its allowed age, or inconsistent;
- the provider cannot determine the answer safely.

An authorization provider must not use a permissive default when a policy lookup times out or fails. Policy cache entries must have explicit expiry/revocation behavior, and security-sensitive operations must not continue on stale grants after their validity boundary.

### 7.3 Scope isolation

Tenant, workspace, and project are separate dimensions. A policy must compare each dimension independently and must not infer that membership in one scope grants membership in another.

Cross-scope access requires an explicit grant and must be visible in the audit decision. Wildcards, global administrators, service identities, and system principals require explicit policy definitions and must not be represented by ambiguous empty strings.

Partition keys may be used for routing or authorization only when the host defines their trust and canonicalization rules. They must not be treated as authenticated identity claims merely because they are present in an event context.

### 7.4 Schema-owner and classification enforcement

The schema registry is the authority for event type, owner, version, classification floor, allowed consumers, and deletion policy. The controller's decision complements those constraints; it cannot override a schema denial or lower a classification.

For Confidential and Restricted events, the runtime must require a registered schema and a configured access controller. A missing schema, owner, or controller is a denial, not an implicit public event.

A schema's `allowedConsumers` list is an independent upper bound. The access controller may narrow it further but must never widen it.

## 8. Operation lifecycle and enforcement points

### 8.1 Publish

For a publication requiring authentication:

1. validate event context and schema identity;
2. authenticate the producer;
3. resolve the registered schema and owner;
4. authorize `Publish` against the resolved event type, channel, classification, and scope;
5. validate the payload against the schema;
6. apply routing and middleware restrictions;
7. only then enqueue, persist, or transmit the event.

The authorization decision must precede externally visible side effects. Durable publication must not write a protected payload to the outbox before required producer authorization succeeds.

### 8.2 Subscribe

Subscription authorization occurs at registration time and binds the consumer to its declared type and scope. The subscription must retain the authenticated principal snapshot required for subsequent delivery decisions.

A successful subscription is not a permanent grant. Delivery-time authorization is still required so revocation, policy changes, and event-specific scope/classification can take effect.

### 8.3 Deliver

Before invoking a subscriber callback, the runtime must:

1. verify the subscription is active and matches the event scope;
2. enforce schema consumer allowlists and route-policy restrictions;
3. authorize `Deliver` for that principal and that event instance;
4. invoke the callback only after all checks succeed.

A denied consumer must not receive the payload through a callback, filter, retry handler, diagnostic hook, or other consumer-controlled extension point. Denial for one consumer must not disclose the event to that consumer through error details.

### 8.4 Replay

Replay is a privileged read path. It must authorize the requester and every requested scope/range before returning payload-bearing records. Pagination cursors must be opaque or integrity-protected when they can be used to cross query boundaries. A caller must not change a tenant, workspace, project, event type, or classification filter while reusing a cursor issued for another authorized query.

Audit-store queries are also replay operations and must be authorized separately from ordinary event replay.

### 8.5 Delete

Deletion must require all of the following:

- an authenticated requester;
- an explicit `Delete` grant for the exact record;
- a registered schema whose deletion policy permits the requested operation;
- a durable deletion/tombstone operation;
- an audit record of the attempt and its outcome.

Deletion must not be implemented as an untracked in-memory removal. Retention expiry, request-driven deletion, and administrative purge are distinct policy paths. A request-driven deletion grant must not bypass backup, journal integrity, or retention-governance rules.

### 8.6 Manage

Management operations include policy changes, credential/key lifecycle administration, audit retention changes, and security configuration changes. They require explicit administrative authorization and should carry a change identifier, actor, target, before/after policy version, and approval reference in the audit detail where those fields are available and safe to retain.

## 9. Audit record contract

### 9.1 Required meaning

`EventAuditRecord` is a metadata-only record of a security-relevant event. It is not a copy of the event and must never contain the event payload, credential, access token, cryptographic key, authentication proof, session secret, or plaintext secret.

The record should capture:

- operation;
- event identity, when one exists;
- stable event type;
- subject identifier, when policy permits;
- source and channel, when policy permits;
- tenant/workspace scope, when policy permits;
- outcome using a bounded, stable vocabulary;
- a safe reason code or sanitized explanation;
- UTC wall-clock timestamp;
- data classification;
- monotonic audit cursor assigned by the durable sink.

The timestamp supports human interpretation; the cursor provides stable ordering within one audit store. Wall-clock timestamps alone must not be used as a uniqueness or ordering guarantee.

### 9.2 Outcome vocabulary

Implementations should use a small, documented set such as `accepted`, `denied`, `rejected`, `failed`, `delivered`, `stored`, `deleted`, and `purged`. The exact vocabulary must remain stable for filtering and operations. Free-form reason text is supplementary and must be sanitized and bounded.

A denied request and an infrastructure failure are not the same outcome. Preserve that distinction without disclosing sensitive policy internals to an untrusted caller.

### 9.3 Classification-aware redaction

Audit metadata is itself sensitive. Redaction must be applied before the sink receives the record and again at any export boundary if the export audience has a narrower clearance.

At minimum:

- **Public/Internal:** retain only fields allowed by the deployment's audit policy.
- **Confidential:** remove or pseudonymize direct subject/source identifiers and replace detailed reason text with a safe classification redaction marker unless an explicitly authorized audit policy permits more.
- **Restricted:** additionally remove tenant/workspace/channel identifiers and any other metadata that could reveal protected scope or identity.

Redaction must be deterministic and irreversible in the persisted audit record. Do not store a second unredacted copy in a side channel. If correlation is required, use a keyed, access-controlled pseudonymous identifier managed outside this header's contract.

### 9.4 Sink semantics and durability

`EventAuditSink::Record` is `noexcept`. Implementations must catch all internal failures and must never allow an exception to escape into event dispatch.

A synchronous call to `Record` does not, by itself, prove that the record is durably committed. A production durable sink must expose health/error state through its own operational interface, preserve monotonic cursors, recover safely after restart, and document its flush/commit semantics.

Deployments that require complete audit coverage must monitor sink health and define an explicit response to audit-storage failure. They must not claim an operation is fully audited merely because a non-throwing callback returned. For high-assurance operations, the host should gate the operation on the durable audit path or use a transactional design that commits the audit decision and protected state change together.

Audit retention and capacity limits must be explicit. Purging is a privileged operation, must itself be audited where feasible, and must preserve cursor monotonicity even when old records are removed.

## 10. Privacy, diagnostics, and error handling

Security diagnostics must help operators distinguish invalid credentials, missing grants, scope mismatch, schema policy denial, revoked identity, unavailable policy service, and audit-storage failure without revealing secrets or protected event data.

Never include in `reason`, logs, metrics, exception text, or audit detail:

- credential bytes or their reversible encoding;
- passwords, bearer tokens, private keys, symmetric keys, or proof material;
- event payload bytes or serialized payload fragments;
- decrypted protected frames;
- cryptographic nonce/tag material when it can aid replay or correlation attacks;
- full policy documents or internal rules that would enable privilege probing.

Error strings must be bounded and safe to return to the caller. Detailed provider diagnostics belong in a protected operator channel with independent access control.

Avoid authorization oracles. Externally visible errors should not reveal whether a protected subject, tenant, event type, or resource exists unless the caller is authorized to learn that fact.

## 11. Concurrency and lifetime requirements

The EventBus may call authentication and authorization from multiple publisher, subscriber, delivery, replay, and maintenance threads.

Implementations must therefore:

- be thread-safe for concurrent calls;
- avoid holding provider locks while invoking arbitrary host callbacks or performing unbounded network I/O;
- use bounded timeouts for remote identity/policy lookups;
- use immutable or safely published policy snapshots;
- define revocation propagation latency;
- avoid deadlocks when the provider reports audit or telemetry events;
- keep the controller alive for the full lifetime of every operation that can reference it;
- ensure that references and views in an authorization request are consumed synchronously and are not retained beyond the call unless copied safely.

The controller interface is shared through `std::shared_ptr<const EventAccessController>`; this expresses shared lifetime and a logically const policy interface, not permission to use unsynchronized mutable state.

Audit sinks may be called from concurrent execution paths. They must serialize durable cursor assignment and journal writes internally and must not rely on callback order as a global ordering guarantee unless they establish one.

## 12. Failure policy

| Failure | Required security behavior |
|---|---|
| No controller while authentication is required | Reject the operation. |
| Authentication fails | Reject before protected side effects. |
| Authorization denies | Do not perform the protected action. |
| Policy service unavailable or decision indeterminate | Deny protected operations. |
| Schema missing for Confidential/Restricted event | Reject. |
| Consumer not in schema allowlist | Do not invoke that consumer. |
| Classification is lower than schema minimum | Reject. |
| Audit sink throws internally | Sink catches it; no exception escapes. |
| Durable audit store becomes unhealthy | Follow the deployment's explicit high-assurance gate/alert policy; never report uncommitted audit data as durable. |
| Credential revoked during a long-lived subscription | Subsequent delivery authorization must observe revocation within the documented propagation bound. |

No failure path may silently downgrade to anonymous access, a broader tenant scope, a weaker classification, or a less restrictive authorization provider.

## 13. Configuration and deployment guidance

`EventBusConfig` is the integration point for the shared access controller, audit sink, and authentication requirements.

A production configuration should:

- provide one authoritative access controller;
- require authenticated producers and subscribers where the application trust model demands it;
- require registered schemas for governed event domains;
- require a persistent, versioned route-policy bootstrap for sensitive/distributed routing;
- provide a durable audit sink with monitored health and documented retention;
- keep secrets outside repository files and event journals;
- configure distributed frame authentication and encryption independently;
- use least-privilege service identities for publishers, subscribers, replay workers, and administrators.

Illustrative host configuration:

```cpp
using namespace GPlatform::Events;

EventBusConfig config;
config.requireSource = true;
config.requireAuthenticatedProducer = true;
config.requireAuthenticatedSubscribers = true;
config.requireRegisteredSchemas = true;
config.accessController = accessController; // host-owned, thread-safe policy
config.auditSink = auditSink;               // host-owned, monitored sink

EventBus bus(std::move(config));
```

The example shows dependency wiring only. The host must construct and provision the controller and sink securely before creating the bus. It must not use a permissive test policy in production.

## 14. Compatibility and API evolution

Changes to this header affect the public EventBus API. Any evolution must:

- preserve existing enum meanings and avoid reusing retired enum values;
- append new aggregate fields where possible to reduce source breakage;
- document default values and the security meaning of empty values;
- avoid adding provider-specific types or third-party headers to this public contract;
- keep the API usable with C++20 and the installed public include tree;
- update the EventBus umbrella header only when new public types are intentionally exported;
- update tests, examples, CMake/install checks, and the matching header documentation together.

A new operation must be added with a precise authorization target, audit semantics, failure behavior, and tests. A new principal claim must define its trusted issuer and scope semantics. A new audit field must define classification/redaction behavior before it is persisted.

## 15. Verification requirements

The security contract is complete only when automated tests cover the behavior, not merely the existence of the types.

### Authentication tests

- valid credential establishes the canonical subject and trusted scope;
- empty, malformed, expired, revoked, and replayed credentials are rejected;
- a caller-supplied `authenticated = true` flag cannot bypass validation;
- authentication failure does not leave trusted claims partially mutated;
- credential material is not copied into event history, audit, logs, or durable event records.

### Authorization tests

- every `EventOperation` has positive and negative policy cases;
- publish, subscribe, and per-event delivery are independently authorized;
- tenant, workspace, project, channel, event type, schema owner, and classification boundaries are enforced;
- cross-tenant and cross-workspace attempts are denied;
- schema consumer allowlists remain mandatory even when the controller would otherwise allow;
- unknown schema owner, missing controller, missing grant, policy timeout, and policy exception fail closed;
- revocation affects subsequent delivery and replay according to the documented bound;
- deletion is denied when the schema's deletion policy does not permit it.

### Audit tests

- allow and deny outcomes are recorded with the correct operation and event identity;
- credentials and payload bytes never appear in serialized audit data;
- Confidential and Restricted records are redacted before persistence;
- cursor values remain monotonic across restart and retention purge;
- query and purge operations require their own authorization;
- full storage, corrupt journal, and I/O failure conditions are observable and never misreported as durable success;
- concurrent writers cannot duplicate or reorder committed cursors.

### Runtime and integration tests

- authorization occurs before enqueue, persistence, transport send, callback invocation, replay return, and deletion;
- one denied subscriber does not block an independently authorized subscriber unless the deployment explicitly defines all-or-nothing fan-out;
- asynchronous, durable, and distributed publication paths enforce the same application-level policy;
- controller and sink implementations remain safe under concurrent access;
- installed consumers can include the public header without relying on private implementation headers.

Tests must use synthetic credentials and isolated temporary storage. They must never embed production secrets or depend on external identity services for deterministic unit coverage.

## 16. Non-goals

This header is not responsible for:

- implementing password storage, OAuth/OIDC, SAML, X.509, certificate issuance, or mTLS;
- encrypting event payloads at rest;
- encrypting distributed frames;
- defining a universal RBAC/ABAC policy language;
- managing operating-system users or filesystem permissions;
- implementing a durable audit journal itself;
- guaranteeing exactly-once event delivery or exactly-once external side effects.

Those capabilities belong to dedicated providers, stores, transports, or host services. This header defines the application-level contract through which the EventBus composes them.

## 17. Related contracts

- `EventContext.hpp`: event identity, source, producer, scope, trace metadata, and data classification.
- `EventSchema.hpp`: schema owner, classification floor, payload/context limits, allowed consumers, retention, and deletion policy.
- `EventSubscriptionOptions.hpp`: consumer identity and subscription scope.
- `EventBusConfig.hpp`: controller/sink wiring and authentication requirements.
- `EventResult.hpp`: externally observable unauthorized and failure outcomes.
- `EventAuditStore.hpp` and `EventAuditStore.cpp`: durable metadata-only audit persistence, query authorization, and retention.
- `detail/EventBusCore.hpp`: runtime enforcement points for publish, subscribe, delivery, and durable deletion.
- `Distributed/DistributedEventSecurity.hpp` and `Distributed/OpenSslSecurityProvider.hpp`: peer/frame authentication and authenticated encryption.
- `SECURITY.md`: distributed transport security provisioning and operational guidance.
- `tests/EventSecurityTests.cpp` and `tests/EventAuditStoreTests.cpp`: application security and audit regression coverage.

## 18. Contract summary

The intended invariant is:

> No event operation crosses a trust boundary without an explicit, operation-specific decision from the configured security policy; no decision is inferred from untrusted metadata; and no credential or protected payload is copied into the audit trail.

Authentication establishes identity. Authorization grants one scoped action. Schema and routing policy remain independent constraints. Classification controls disclosure. Audit records preserve accountability without becoming a second payload store. All uncertain security decisions fail closed.
