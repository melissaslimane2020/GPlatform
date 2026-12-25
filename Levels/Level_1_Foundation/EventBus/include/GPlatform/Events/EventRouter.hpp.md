# EventRouter.hpp — Normative API, Routing, and Policy Contract

> **Document type:** Header-specific engineering specification  
> **Owning component:** Level 1 Foundation / EventBus  
> **Public header:** `include/GPlatform/Events/EventRouter.hpp`  
> **Namespace:** `GPlatform::Events`  
> **Language baseline:** C++20  
> **Status:** Normative design and usage contract for the public EventRouter API

---

## 1. Purpose

`EventRouter` is the EventBus component responsible for deciding whether a particular event type may be routed through a requested channel and execution scope. It is a policy decision point, not a transport, dispatcher, subscriber registry, authentication provider, or event serializer.

Its decision must be deterministic, explainable, bounded, concurrency-safe, and fail-closed whenever the event's classification or deployment policy requires an explicit authorization route.

The router supports two levels of routing policy:

1. **Legacy channel registration:** associates a C++ event type with one or more channel names. This is a compatibility facility for explicitly permitted local, non-sensitive use.
2. **Scoped, versioned route rules:** associate an event type with a channel and optional tenant, workspace, project, partition-prefix, schema-version, and schema-field constraints. These rules are the required model for sensitive and distributed event delivery.

For deployments that require durable policy state, the router additionally supports journal-backed policy snapshots, exact-version bootstrap, explicit audited rollback, and policy health reporting.

The central invariant is:

> An event is routable only when the active policy explicitly permits its event type, channel, scope, schema constraints, and applicable classification requirements. Missing, ambiguous, stale, unhealthy, or unverifiable policy state must never be interpreted as permission.

## 2. Architectural ownership and boundaries

### 2.1 Ownership

The router belongs to **Level 1 Foundation / EventBus**. It provides a reusable foundation-level routing decision to the EventBus and other authorized Level 1 integration points.

The EventRouter owns:

- Registration and removal of legacy event-type/channel associations.
- Registration and removal of in-memory scoped route rules.
- Validation and evaluation of route rules.
- Selection of the active rule version for an event type.
- Deterministic specificity evaluation and conflict handling.
- Optional schema-field allowlist evaluation when the caller supplies the schema field set.
- Explicit local unregistered-route fallback configuration.
- Durable route-policy journal initialization and replay.
- Binding runtime C++ event types to stable persisted event-type identities.
- Atomic, complete policy-version commits.
- Explicit compare-and-activate rollback to a retained version.
- Policy health, active-version decisions, and ordered policy audit entries.

### 2.2 Responsibilities owned elsewhere

EventRouter does **not** own:

| Concern | Owner / boundary |
|---|---|
| Event payload serialization and deserialization | Event serializer / persistence boundary |
| Event schema registration, compatibility, and descriptor ownership | Event schema registry |
| Authentication of producers and subscribers | Event principal and access-controller integration |
| Authorization of a principal to act for a schema owner | EventBus access-control boundary |
| Subscriber registration, lifetime, pause/resume, and callback admission | Subscription registry / EventBus |
| Callback ordering, fan-out, queue admission, and execution | Dispatch engine, delivery executor, and EventBus |
| Durable event publication, event history, checkpoints, and outbox delivery | Their respective stores and services |
| Network transport, peer authentication, and remote framing | Distributed transport and security components |
| OS-level file permissions, encryption at rest, backup custody, and operator identity | Deployment host and platform security controls |

A successful route decision is necessary but is not a substitute for authentication, schema validation, consumer authorization, or transport security. The EventBus must enforce those independent controls at their proper boundaries.

### 2.3 Dependency direction

The public router depends on the event context contract and the EventJournal abstraction. It must not depend on higher-level project, editor, studio, rendering, or application modules.

The header is a public C++20 API and is installed with the EventBus public headers. Consumers should include the public header through the GPlatform Events include path rather than depending on private implementation paths.

## 3. Public data contracts

### 3.1 EventRouteRule

An `EventRouteRule` describes one candidate permission for an event type.

| Field | Meaning | Contract |
|---|---|---|
| `version` | Policy snapshot version | Positive; all rules in one committed snapshot use the same version |
| `channel` | Required event channel | Non-empty, bounded, and exact-match |
| `tenantId` | Optional tenant scope | Empty means no tenant restriction for ordinary local rules; sensitive/distributed rules must be tenant-scoped |
| `workspaceId` | Optional workspace scope | When non-empty, must equal the event context value |
| `projectId` | Optional project scope | When non-empty, must equal the event context value |
| `partitionPrefix` | Optional partition-key prefix | When non-empty, the context partition key must start with this prefix |
| `minSchemaVersion` | Inclusive lower schema-version bound | Zero means no lower bound |
| `maxSchemaVersion` | Inclusive upper schema-version bound | Zero means no upper bound |
| `allowedFields` | Permitted schema field names | Unique, non-empty field identifiers; interpreted as an allowlist when field checking is requested |

A rule matches only when its channel and every populated scope/schema constraint match the supplied `EventContext`.

An empty optional scope field is a wildcard only where the policy classification permits it. It must not be used to weaken tenant isolation for Confidential or Restricted events or for distributed delivery.

### 3.2 Rule validity

A valid rule must satisfy all of the following:

- Its channel is present, no longer than 256 bytes, and contains no embedded NUL.
- Its version is non-zero.
- Tenant, workspace, and project identifiers are each no longer than 256 bytes and contain no embedded NUL.
- Its partition prefix is no longer than 512 bytes and contains no embedded NUL.
- If both schema bounds are non-zero, the minimum is not greater than the maximum.
- It contains no more than 4,096 allowed-field entries.
- Every allowed-field name is non-empty, no longer than 65,535 bytes, and contains no embedded NUL.
- Allowed-field names are unique within the rule.
- The aggregate allowed-field-name storage is bounded to 1 MiB.
- A persisted snapshot also fits the EventJournal maximum record payload after encoding.

The implementation must reject invalid input before mutating active policy state. Validation failure must not partially register a rule or activate a version.

### 3.3 EventRouteDecision

Every explainable decision contains:

- `allowed`: whether this route is permitted.
- `ruleVersion`: the selected active policy version, or zero when the decision is based on a legacy route or no active scoped version can be selected.
- `reason`: a stable, non-empty diagnostic explanation suitable for logs and tests.

The reason is diagnostic metadata, not an authorization token. Callers must use `allowed` as the decision result and must not parse human-readable reason text to implement security policy.

A denial should identify the broad cause without exposing secrets, credentials, payload contents, or unnecessary sensitive metadata.

### 3.4 EventRoutePolicyAuditEntry

A policy audit entry identifies:

- The stable event-type name.
- The action (`commit` or `rollback`).
- The previous active version.
- The resulting active version.
- The journal sequence associated with the durable action.

Audit history records policy transitions, not event payloads. It must remain ordered according to committed journal sequence.

## 4. Routing decision contract

### 4.1 Classification-aware explicit routing

The router must require explicit routing when either:

- The caller sets `requireExplicit`; or
- The event context classification is Confidential or Restricted.

The classification rule is mandatory and cannot be disabled by passing `false` for `requireExplicit`.

For explicit routing:

- A legacy channel-only registration is insufficient.
- An unregistered-local fallback is insufficient.
- A scoped rule must match the event channel and applicable scope.
- Tenant identity must be present in the event context and the matching rule must specify the same tenant.
- If durable route policies are enabled, the event type must be bound to a healthy persisted policy.
- A missing or mismatched active policy version is a denial or bootstrap failure, never permission.

Public and Internal events may use legacy local routing only where the host has deliberately opted into that compatibility behavior.

### 4.2 Scoped matching

A scoped rule is a candidate only if all of these conditions hold:

1. The rule channel is non-empty and equals `EventContext::channel`.
2. Every non-empty tenant, workspace, and project selector equals the corresponding context field.
3. An empty partition prefix is unrestricted; otherwise the context partition key starts with that prefix.
4. A zero schema lower bound is unrestricted; otherwise the context schema version is at least the lower bound.
5. A zero schema upper bound is unrestricted; otherwise the context schema version is no greater than the upper bound.

No partial match grants access. Missing context values do not satisfy a populated selector.

### 4.3 Active policy version

Only rules belonging to the event type's active version participate in a decision.

The router must never combine rules from different versions into one effective policy. A candidate update is a complete policy snapshot, not a set of independently visible partial edits.

For a persisted policy, the active version is the version recovered from the journal and validated during bootstrap, or the version most recently committed through the explicit policy-update API.

### 4.4 Specificity and deterministic conflict resolution

When more than one active rule matches, the router evaluates specificity using a deterministic ordering:

1. The number of populated scope selectors among tenant, workspace, project, and partition prefix.
2. The length of the partition prefix.
3. The number of configured schema-version bounds.

The lexicographically most-specific matching rule group determines the result.

Rules tied at the highest specificity must be combined conservatively: every equally specific matching rule must permit the requested field set. A permissive rule must not override an equally specific restrictive rule.

A less-specific allow rule must not override a more-specific deny caused by a field allowlist. Rule insertion order must not affect the result.

The decision must be stable for the same event type, context, active snapshot, and schema field input.

### 4.5 Schema-field allowlists

Field checking is optional at the API boundary because the caller may not always have a schema descriptor available. When the caller requests field checking:

- An empty requested field set has no field names to reject.
- A non-empty requested field set requires the selected rule to provide an allowlist.
- Every requested field must be present in the selected allowlist.
- A missing allowlist is not an implicit allow-all.
- Equally specific rules are combined with deny precedence.

The EventBus integration should supply the registered schema descriptor's complete field-name set whenever the policy is intended to constrain the event schema. Callers must not supply a reduced or untrusted field list to bypass schema-field enforcement.

### 4.6 Legacy channel routes

The legacy `Add(type, channel)` API is retained for compatibility. It creates an exact event-type/channel association, not a tenant-aware security policy.

Legacy routes:

- Are suitable only for local compatibility scenarios where explicit routing is not required.
- Must not authorize Confidential or Restricted events.
- Must not authorize distributed delivery that requires tenant-scoped policy.
- Must not override a scoped policy for the same event type.
- Must be removed or migrated when the application adopts scoped routing.

The string-only `Allows(type, channel)` overload is a legacy convenience query. It has no event context, classification, tenant, workspace, project, partition, schema-version, or field information. It must never be used as the security gate for sensitive or distributed publication. Use `Explain(type, context, ...)` or the context-aware `Allows` overload instead.

### 4.7 Unregistered local fallback

The default is deny.

`SetAllowUnregisteredLocal(true)` is an explicit compatibility opt-in for local, non-sensitive events without a registered route. It is not a general allow-all switch.

The fallback must not permit:

- Confidential or Restricted events.
- Calls that require explicit routing.
- Distributed event delivery.
- An event type whose scoped policy explicitly denies the route.
- A route when durable policy health or bootstrap requirements are not met.

Production deployments should prefer explicit route registration and keep the fallback disabled.

## 5. Public API behavior

### 5.1 Persistence lifecycle

#### `EnablePersistence(path, error)`

Initializes the route-policy journal and reconstructs policy state from its records.

Contract:

- The path must be non-empty.
- Persistence may be enabled only once per router instance.
- Journal creation/opening and replay must complete before the router reports persistence enabled.
- Replay accepts only the route-policy record types defined by this contract.
- Every record must decode completely and pass semantic validation.
- Commit versions must be strictly increasing for each stable event-type identity.
- Rollbacks must reference an existing retained version and the expected active version at that point in the journal.
- Unknown record types, malformed records, invalid transitions, or journal replay failures reject initialization.
- Recovered state is published to the router only after the complete replay succeeds.
- A failed initialization must not expose a partially restored policy map.

The journal is dedicated to route-policy records. It must not be shared with an unrelated EventJournal consumer that writes other record types.

The host must call this method during startup, before the EventBus accepts sensitive or distributed events.

#### `BindPersistentPolicy(type, stableEventType, expectedVersion, error)`

Binds a C++ `std::type_index` to a stable, deployment-independent event-type identity and verifies the expected active policy version.

Contract:

- Persistence must already be enabled and healthy.
- The stable event-type identity must be non-empty, bounded, and contain no embedded NUL.
- The expected version must be positive.
- A C++ event type cannot be rebound to a different stable identity.
- The stable identity must exist in recovered policy state.
- Its active version must exactly equal the expected version.
- A missing or mismatched version is a startup error.
- A successful binding installs the complete active snapshot for that C++ type.

Stable identities must not be derived from compiler-specific RTTI names, memory addresses, build paths, or other unstable implementation details. They should be version-controlled schema/event names.

#### `CommitPolicy(type, stableEventType, version, rules, error)`

Commits one complete immutable policy snapshot.

Contract:

1. Validate the identity, positive version, non-empty rule set, rule count, and every rule.
2. Require every rule's version to equal the requested snapshot version.
3. Reject versions that do not strictly advance the latest committed version.
4. Reject identity conflicts with an existing C++ type binding.
5. Encode the complete snapshot within the EventJournal record-size limit.
6. Append the commit record durably.
7. Only after a committed append, activate the new snapshot in memory and update the audit trail.

An invalid candidate or failed append must not activate a partial or uncommitted policy. If the journal reports an uncertain durability outcome, the router must mark policy health as failed and deny sensitive/distributed routing until explicit recovery and validation.

Once persistence is enabled, incremental `AddRule` and `RemoveRule` mutations are disabled. Policy changes must use complete snapshots through `CommitPolicy`.

#### `RollbackPolicy(type, stableEventType, targetVersion, expectedActiveVersion, error)`

Performs an explicit, audited activation of a retained historical snapshot.

Contract:

- Persistence must be enabled and healthy.
- The event type must already be bound to the specified stable identity.
- The current active version must equal `expectedActiveVersion`.
- The target version must exist and be older than the expected active version.
- The rollback record must be durably appended before in-memory activation changes.
- The target snapshot is activated only after the append is committed.
- Historical snapshots remain retained.
- A stale expected version, missing target, identity mismatch, or failed append rejects the rollback.

Rollback is an administrative policy transition, not an automatic recovery heuristic. Loading a journal, encountering a failed update, or removing a rule must never silently reactivate an older version.

### 5.2 In-memory rule management

#### `Add(type, channel)`

Adds an exact legacy channel association. Invalid channel values are rejected with `std::invalid_argument`. Re-adding an existing channel must not create duplicate effective registrations.

#### `Remove(type, channel)`

Removes the exact legacy association. It returns whether an association was removed. It does not mutate scoped rules or durable policy history.

#### `AddRule(type, rule)`

Adds one valid in-memory scoped rule when durable policy mode is not enabled. It rejects invalid rules, duplicate rules, and stale versions. It must not expose partially validated rule state.

In-memory policy updates should be completed during controlled configuration/bootstrap, not concurrently with security-sensitive publication.

#### `RemoveRule(type, version)`

Removes the in-memory rules for the specified version when durable policy mode is not enabled. It must not be treated as a rollback mechanism for persisted policies.

#### `SetAllowUnregisteredLocal(allow)`

Changes the explicit local compatibility fallback. This setting must not weaken the mandatory classification and explicit-routing rules.

### 5.3 Queries

| API | Required meaning |
|---|---|
| `HasRoutes(type)` | Whether legacy routes or scoped rules are registered for the type |
| `Routes(type)` | A value snapshot of legacy channel registrations |
| `Rules(type)` | A value snapshot of registered scoped rules |
| `Explain(type, context, ...)` | Full decision, active version, and diagnostic reason |
| `Allows(type, context, requireExplicit)` | Context-aware boolean decision |
| `Allows(type, channel)` | Legacy channel-only query; not a sensitive-event authorization gate |
| `AllowsFields(type, context, fields)` | Context-aware decision with requested schema-field checking |
| `PersistenceEnabled()` | Whether durable policy mode has been successfully initialized |
| `PersistenceHealthy()` | Whether initialized durable policy state remains healthy |
| `PolicyAudit()` | Ordered value snapshot of committed policy transitions |

Query methods must return snapshots or values, not references into mutable internal maps or vectors.

## 6. Durable journal format and recovery contract

### 6.1 Record types

The route-policy journal uses two logical record types:

- `RoutePolicyCommit`: stable event identity, snapshot version, and the complete set of route rules.
- `RoutePolicyRollback`: stable event identity, expected active version, and target retained version.

The EventJournal supplies record framing, sequence numbers, checksums, append durability reporting, replay, and its own process-level file coordination.

### 6.2 Encoding

The router's binary payload encoding is little-endian and length-delimited. Strings are encoded with a fixed-width length followed by their exact byte sequence. Integer fields use fixed-width representations. Decoding must validate every length before reading or allocating based on it.

The decoder must reject:

- Truncated length prefixes or values.
- String lengths exceeding the format limit.
- Embedded NUL bytes in identifiers.
- Invalid or zero policy versions.
- Empty policy snapshots.
- Excessive rule or field counts.
- Invalid schema bounds.
- Duplicate or invalid allowed fields.
- Unexpected trailing bytes.
- Payloads exceeding the EventJournal record ceiling.

A record is either accepted in full or rejected in full. Partial decoding must never create active policy state.

### 6.3 Replay invariants

Replay reconstructs each stable event identity independently. For each identity:

- Commit versions advance monotonically.
- The latest committed version and currently active version are distinct concepts because an explicit rollback can reactivate an older retained version.
- A rollback must match the active version expected by the record.
- A rollback target must already exist in retained history.
- Every transition is reflected in audit order using the journal sequence.
- An invalid transition invalidates initialization rather than being skipped.

No automatic policy migration, implicit version selection, or silent repair is performed by the router. Version migration is an explicit deployment responsibility.

### 6.4 Durability and health

The router must distinguish a rejected append from an uncertain durability result as defined by the EventJournal append contract. It must never report an uncommitted candidate as active.

After an uncertain commit or rollback outcome, the safe state is unhealthy policy persistence. Sensitive and distributed routing must fail closed until the host performs a controlled recovery/restart and validates the journal.

The router does not claim to provide encryption at rest, remote backup, tamper-proof operator identity, or protection against an attacker who can rewrite both the journal and its storage environment. Those guarantees belong to deployment storage and security controls.

## 7. Thread safety and lifecycle

### 7.1 Synchronization

All access to mutable router state must be synchronized. This includes:

- Legacy route maps.
- Scoped rule maps and active-version state.
- Persistent type bindings.
- Durable policy snapshots.
- Journal ownership and persistence-health state.
- Policy audit history.
- The local fallback setting.

The mutex protects router-owned state. Callers must not assume that a returned vector remains synchronized with later updates; query results are independent snapshots.

### 7.2 Locking discipline

The router must not invoke arbitrary application callbacks while holding its state mutex. Journal operations are internal persistence operations and must follow a documented lock order with EventJournal. No code path may acquire locks in an inconsistent order.

The EventBus startup contract must complete persistent-policy initialization and binding before dispatch workers begin accepting work. Policy updates should be coordinated with the host's publication/configuration lifecycle so that each decision observes one complete active snapshot.

### 7.3 Object lifetime

An EventRouter is owned by its containing EventBus or by the explicit host that constructs it. It must outlive all calls made through it. It is not safe to destroy a router while another thread is evaluating a route or mutating policy.

The router does not own event objects, subscription handles, callback lifetimes, or dispatch work.

## 8. Security and privacy requirements

The router is part of the authorization boundary for event routing and must follow these requirements:

1. **Default deny:** no matching route means denial.
2. **Tenant isolation:** sensitive/distributed routes require a non-empty tenant in both context and matching rule.
3. **No legacy bypass:** channel-only routes and unregistered-local fallback never authorize sensitive/distributed delivery.
4. **Classification monotonicity:** a caller cannot lower the explicit-routing requirement by passing a weaker boolean argument.
5. **Schema-field restriction:** when field checks are requested, missing allowlists deny non-empty field sets.
6. **Specificity deny precedence:** equally specific conflicts are resolved conservatively.
7. **Version integrity:** only one complete active policy version is evaluated.
8. **Durability integrity:** sensitive/distributed routing fails closed if required durable policy is absent, unbound, mismatched, or unhealthy.
9. **Bounded input:** strings, rule counts, field counts, and serialized payloads are validated against explicit limits.
10. **No secret leakage:** diagnostic reasons and audit entries do not contain credentials, principal proof bytes, event payloads, or secret material.
11. **Independent authorization:** route permission does not replace principal authentication, schema-owner authorization, or consumer allowlists.
12. **Operational protection:** policy journal directories and backups must be writable only by the intended service identity and authorized operators.

The router's audit entry identifies policy transitions. It is not a complete audit of every event publication or every denied routing attempt. EventBus diagnostics and audit facilities own those records.

## 9. Failure behavior

| Failure condition | Required behavior |
|---|---|
| Empty or malformed channel | Reject registration |
| Invalid rule or invalid schema bounds | Reject without mutation |
| Duplicate in-memory rule | Reject without duplicate insertion |
| Stale in-memory rule version | Reject |
| Attempt to incrementally edit a persisted policy | Reject |
| No matching scoped rule | Deny |
| Missing tenant for explicit routing | Deny |
| Sensitive event with only a legacy route | Deny |
| Sensitive event relying on local fallback | Deny |
| Non-empty requested fields with no allowlist | Deny |
| Most-specific allowlist excludes a requested field | Deny |
| Conflicting equally specific rules | Deny unless every tied rule permits |
| Missing persistent policy binding | Deny sensitive/distributed routing |
| Expected bootstrap version mismatch | Fail startup |
| Unknown or malformed journal record | Fail persistence initialization |
| Non-monotonic commit history | Fail persistence initialization |
| Invalid rollback transition | Fail persistence initialization |
| Durable append not committed | Do not activate candidate |
| Uncertain journal durability | Mark unhealthy and fail closed |
| Rollback expected-version mismatch | Reject without mutation |
| Journal unavailable or unhealthy | Deny sensitive/distributed routing |

A failure must not silently downgrade to a legacy route, unregistered fallback, older version, or permissive default.

## 10. Recommended integration sequence

### 10.1 Local, non-sensitive application

For a deliberately local compatibility scenario:

1. Construct the EventBus.
2. Register the event schema where schema governance is enabled.
3. Register the event type/channel association.
4. Keep unregistered fallback disabled unless a documented compatibility requirement exists.
5. Publish with a complete EventContext.
6. Treat the EventBus result as authoritative; do not use a channel-only query as a substitute for publication validation.

### 10.2 Confidential, Restricted, or distributed application

The production sequence is stricter:

1. Define stable schema/event identities and owners.
2. Define complete tenant-scoped route snapshots with explicit channel and scope constraints.
3. Configure the EventBus to require persistent route policies.
4. In the synchronous bootstrap callback, open the dedicated policy journal.
5. Bind every required C++ event type to its stable event identity and exact expected active version.
6. Fail EventBus construction if any required policy cannot be recovered or verified.
7. Configure the access controller and producer/subscriber authentication requirements independently.
8. Register schema descriptors and enforce consumer allowlists.
9. Only after successful construction, accept publications.
10. For a policy update, validate and commit a complete higher version.
11. For rollback, supply the expected current version and an authorized older retained version.
12. Monitor persistence health and policy audit history through the host's diagnostics/operations layer.

### 10.3 Bootstrap example

```cpp
#include <GPlatform/Events/EventBus.hpp>

#include <filesystem>
#include <string>
#include <typeindex>

using namespace GPlatform::Events;

EventBusConfig MakeConfig(const std::filesystem::path& policyJournalPath)
{
    EventBusConfig config;
    config.requirePersistentRoutePolicies = true;

    config.routePolicyBootstrap =
        [policyJournalPath](EventRouter& router, std::string& error) {
            if (!router.EnablePersistence(policyJournalPath, error)) {
                return false;
            }

            if (!router.BindPersistentPolicy(
                    typeid(MySensitiveEvent),
                    "my-domain.sensitive-event",
                    12,
                    error)) {
                return false;
            }

            return true;
        };

    return config;
}

// Construction completes policy bootstrap before dispatch workers are created.
// If bootstrap fails, construction fails and the application must not publish.
EventBus bus(MakeConfig(policyJournalPath));
```

The stable identity and expected version above are deployment configuration, not values to discover dynamically from an untrusted event.

### 10.4 In-memory scoped policy example

```cpp
EventRouter router;

EventRouteRule rule;
rule.version = 1;
rule.channel = "workspace.events";
rule.tenantId = "tenant-a";
rule.workspaceId = "workspace-7";
rule.projectId = "project-9";
rule.partitionPrefix = "partition-";
rule.minSchemaVersion = 3;
rule.maxSchemaVersion = 3;
rule.allowedFields = {"value", "status"};

if (!router.AddRule(typeid(MyEvent), std::move(rule))) {
    throw std::runtime_error("Could not register event route rule");
}

EventContext context;
context.channel = "workspace.events";
context.tenantId = "tenant-a";
context.workspaceId = "workspace-7";
context.projectId = "project-9";
context.partitionKey = "partition-42";
context.schemaVersion = 3;
context.classification = DataClassification::Confidential;

const auto decision = router.Explain(
    typeid(MyEvent),
    context,
    true,
    {"value", "status"},
    true);

if (!decision.allowed) {
    // Report the decision through the application's diagnostics boundary.
}
```

For production-sensitive deployments, use persistent policy bootstrap rather than relying solely on process-local rule configuration.

### 10.5 Atomic policy update example

```cpp
std::vector<EventRouteRule> nextRules;

// Build and validate the complete version-13 snapshot before committing.
EventRouteRule nextRule;
nextRule.version = 13;
nextRule.channel = "workspace.events";
nextRule.tenantId = "tenant-a";
nextRule.allowedFields = {"value", "status"};
nextRules.push_back(std::move(nextRule));

std::string error;
if (!router.CommitPolicy(
        typeid(MySensitiveEvent),
        "my-domain.sensitive-event",
        13,
        std::move(nextRules),
        error)) {
    // Keep the previous committed policy; surface the failure operationally.
}
```

Do not simulate a snapshot update by calling `AddRule` repeatedly. A complete snapshot is the atomic policy unit.

### 10.6 Explicit rollback example

```cpp
std::string error;
const bool rolledBack = router.RollbackPolicy(
    typeid(MySensitiveEvent),
    "my-domain.sensitive-event",
    12, // retained target version
    13, // expected currently active version
    error);

if (!rolledBack) {
    // No rollback should be assumed. Inspect the returned failure.
}
```

The expected active version is a concurrency guard against stale administrative actions.

## 11. Testing contract

The EventRouter test suite must verify behavior, not merely API compilation.

### 11.1 Rule validation

- Empty channel and embedded NUL rejection.
- Channel, tenant, workspace, project, and partition length boundaries.
- Zero rule version rejection.
- Invalid minimum/maximum schema ranges.
- Allowed-field count, length, aggregate-byte, duplicate, empty, and embedded-NUL limits.
- Serialized snapshot size limit.
- No partial state mutation after invalid input.

### 11.2 Decision semantics

- Default deny for an unregistered event type.
- Exact legacy channel matching.
- Explicit-routing rejection of legacy routes.
- Local fallback only when explicitly enabled.
- Classification-driven explicit routing even when the caller passes `false`.
- Tenant, workspace, project, partition-prefix, and schema-version matching.
- Missing context values for populated selectors.
- Active-version-only matching.
- Specificity ordering and deterministic ties.
- Deny precedence for conflicting equal-specificity rules.
- Field allowlist success, rejection, and missing-allowlist behavior.
- Stable decision reason and returned rule version.

### 11.3 Persistence and recovery

- Successful initialization of an empty dedicated journal.
- Replay of multiple event identities.
- Monotonic version commits.
- Exact-version binding.
- Missing identity and mismatched expected version.
- Commit record truncation and invalid lengths.
- Unknown record type and trailing bytes.
- Invalid rule data inside a persisted snapshot.
- Non-monotonic commit history.
- Valid rollback and invalid rollback target.
- Expected-version conflict.
- Restart recovery after commit and rollback.
- Failed append does not activate a candidate.
- Uncertain append marks the router unhealthy.
- Unhealthy or unbound policy denies explicit routing.
- Audit entries preserve action order and journal sequence.

### 11.4 Concurrency and lifecycle

- Concurrent decision queries.
- Query snapshots remain valid after later mutations.
- Concurrent route registration and decision evaluation do not race.
- A decision observes one complete policy snapshot.
- No callback is invoked while the router mutex is held.
- Startup bootstrap completes before EventBus dispatch workers accept work.
- Destruction occurs only after all users of the router have stopped.

### 11.5 Integration and security

- EventBus rejects sensitive publication without a scoped tenant route.
- EventBus rejects a route that matches the channel but not the tenant.
- Schema field allowlists are evaluated against the registered schema descriptor.
- Principal authentication and schema-owner authorization remain independently enforced.
- Consumer allowlists remain enforced independently of route permission.
- Confidential/Restricted diagnostics and history follow the classification redaction contract.
- Distributed delivery cannot use legacy channel-only authorization.

The existing EventBus routing contract tests are the primary integration reference for scoped routes, version changes, default-deny behavior, field allowlists, metadata budgets, owner-aware authorization, and durable policy recovery. New tests should extend those contracts rather than duplicate them with weaker assertions.

## 12. Performance and resource expectations

The router is on the publication decision path. Its work must remain bounded by validated policy sizes.

- Rule and field counts must be bounded before insertion or replay.
- Journal record payloads must remain within EventJournal limits.
- Decision evaluation must not allocate unbounded intermediate state.
- Query APIs that return collections copy only the bounded registered state.
- No network operation, user callback, or blocking subscriber work belongs in route evaluation.
- Persistent journal replay belongs to startup/bootstrap, not to each publication.
- Route decisions must not perform filesystem access after successful bootstrap.
- Hosts should benchmark representative rule counts, scope depth, and field-list sizes before selecting production limits.

The router does not promise constant-time evaluation. If policy cardinality becomes large, an indexed implementation may be introduced only if it preserves exact matching, specificity, tie-deny semantics, version isolation, and deterministic results.

## 13. Compatibility and evolution

- Legacy channel APIs remain available for compatibility but are not a security substitute for scoped rules.
- New policy capabilities must preserve default-deny and classification-driven explicit routing.
- Persisted record formats require explicit versioning before incompatible changes.
- Recovery must either understand a record format or fail clearly; it must not guess.
- Stable event-type identities must survive compiler, platform, and build changes.
- A policy schema migration must be explicit, tested, and operationally recoverable.
- Public API changes must preserve the installed-header and C++20 contract.
- Any change to specificity, tie resolution, tenant requirements, or rollback semantics is a security-relevant behavior change and requires dedicated regression tests and release notes.

## 14. Non-goals

EventRouter is not intended to:

- Deliver or dispatch events.
- Select subscribers or execute callbacks.
- Authenticate users, services, peers, or producers.
- Replace schema validation or schema ownership.
- Encrypt policy journals or event payloads.
- Provide a general-purpose policy language or arbitrary expression evaluator.
- Make policy changes through implicit hot reload.
- Infer permissions from event names, source strings, or channel naming conventions.
- Guarantee exactly-once event delivery.
- Replace transport-level authorization or peer security.
- Store a complete audit trail of every publication and delivery attempt.

## 15. Operational checklist

Before enabling sensitive or distributed event publication, verify:

- [ ] The EventBus is configured to require persistent route policies.
- [ ] The route-policy journal is dedicated, durable, and protected by OS permissions.
- [ ] Every required event type has a stable identity.
- [ ] Every required policy has an explicit expected active version.
- [ ] Bootstrap opens the journal and binds all required event types.
- [ ] Bootstrap completes before dispatch workers accept work.
- [ ] Every sensitive/distributed rule is tenant-scoped.
- [ ] Channel, workspace, project, partition, and schema constraints are explicit where required.
- [ ] Schema field allowlists are complete and tested.
- [ ] Principal authentication and schema-owner authorization are configured separately.
- [ ] Consumer allowlists are configured and enforced.
- [ ] Policy health is monitored.
- [ ] Commit and rollback operations are authorized and audited.
- [ ] Backups and recovery procedures are tested.
- [ ] No production path relies on channel-only `Allows` or unregistered-local fallback for sensitive events.

## 16. Source and relationship map

The contract is defined around the public EventRouter API and its direct EventBus integration. The most relevant neighboring contracts are:

- `EventContext.hpp`: event identity, channel, tenant/workspace/project/partition scope, schema version, classification, tracing metadata, and context validation.
- `EventJournal.hpp`: durable append, replay, record sequence, integrity checks, and journal resource limits.
- `EventBus.hpp` and the EventBus core: publication integration, persistent-policy bootstrap, schema integration, and publication rejection.
- `EventSchemaRegistry`: stable schema identity, schema version, owner, classification, and field descriptors.
- `EventSubscriptionOptions.hpp` and subscription registry: subscriber identity and scope constraints.
- `EventSecurity` and access-controller integration: principal authentication, owner-aware authorization, and consumer restrictions.
- `tests/EventRoutingContractTests.cpp`: routing, scoped policy, field filtering, authorization integration, and durable policy regression coverage.

The router's public contract should be read together with these boundaries. No single route decision can replace the full EventBus security and delivery pipeline.
