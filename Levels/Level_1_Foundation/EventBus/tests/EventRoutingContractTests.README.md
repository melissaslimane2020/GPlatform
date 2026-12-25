# EventRoutingContractTests — Normative Engineering README

## 1. Purpose and normative status

This document defines the required engineering contract, intended scope, verification model, and acceptance criteria for:

`Levels/Level_1_Foundation/EventBus/tests/EventRoutingContractTests.cpp`

It describes what this test must guarantee as the EventBus routing contract evolves. It is not a line-by-line description of the current implementation, and it does not certify that every requirement below is already implemented or passing.

The test is a security-sensitive contract test for the boundary between an event producer, the EventBus schema registry, the route-policy engine, the access controller, and eligible consumers. Its primary responsibility is to prove that routing decisions are explicit, scoped, explainable, versioned where required, and fail closed when trust or policy prerequisites are absent.

The test must validate externally observable behavior through the public EventBus and EventRouter contracts. It must not become a second implementation of routing logic or depend on private implementation details merely to make assertions easier.

## 2. Ownership and architectural boundary

- **Owning level:** Level 1 — Foundation.
- **Owning system:** EventBus.
- **Test source:** `tests/EventRoutingContractTests.cpp`.
- **Production public surface:** `include/GPlatform/Events/Events.hpp`, `EventBus.hpp`, `EventRouter.hpp`, `EventSecurity.hpp`, `EventSchema.hpp`, and their documented public dependencies.
- **Production target:** `GPlatform::Events`.
- **Test target:** `EventRoutingContractTests`.
- **CTest identity:** `GPlatform.Events.EventRoutingContractTests`.
- **Language contract:** C++20.
- **Test registration owner:** `EventBus/tests/CMakeLists.txt`.

The test must consume the same public target and configuration that a real Level 1 client uses. It must not compile production implementation files a second time, link private object files, duplicate the router, or substitute mocks for the actual route-policy engine.

The test may use controlled test doubles for external policy decisions, such as an `EventAccessController`, but the routing, schema registration, EventBus dispatch, persistence bootstrap, and observable result must be exercised through the real production components.

### 2.1 Ownership separation

The following responsibilities must remain distinct:

| Component | Owns | Must not be confused with |
|---|---|---|
| EventSchemaRegistry | Event identity, schema descriptor, schema version, validation and ownership metadata | Route selection or user authentication |
| EventRouter | Route rules, scope matching, specificity, active policy version and route explanation | Consumer business logic or schema ownership |
| EventAccessController | Authentication and authorization decisions | Route matching or payload validation |
| EventBus | Publish/subscribe orchestration, lifecycle and delivery result | A replacement for the policy authority |
| EventHistory / audit facilities | Retained diagnostic or audit evidence under classification policy | An unrestricted copy of event context |
| EventRoutingContractTests | Verification of the public contract across these boundaries | Production policy or a second routing implementation |

A failure must be attributed to the correct boundary. For example, a route match does not prove authorization, successful authentication does not prove schema validity, and a successful publish result must not be interpreted as proof that every possible downstream side effect completed.

## 3. Core invariants

The test suite must preserve these invariants across supported builds and future refactoring:

1. **Default deny:** absence of an explicit route is rejection unless a narrowly scoped local-development fallback has been deliberately enabled.
2. **Sensitive-route strictness:** Confidential and Restricted events require explicit, appropriately scoped routing. A legacy channel-only route or an unregistered-local fallback must not bypass this requirement.
3. **Tenant isolation:** a route belonging to one tenant must not authorize another tenant.
4. **Scope isolation:** workspace, project and partition constraints must be enforced exactly as declared by the active rule.
5. **Schema binding:** event type, stable schema identity and schema version must agree with the registered contract and route policy.
6. **Field minimization:** a route that does not explicitly permit the required schema fields must not expose those fields to the route.
7. **Deterministic specificity:** the most-specific matching policy governs the decision; equally specific conflicting rules must not produce an accidental allow.
8. **Explicit versioning:** policy versions must be observable and monotonic for normal commits. Rollback must be an explicit, audited operation.
9. **Fail-closed persistence:** an unhealthy or unavailable required policy journal must never silently fall back to permissive in-memory routing.
10. **Bootstrap before service:** required persistent policy restoration and binding must complete before EventBus workers can process events.
11. **Authorization independence:** a matching route cannot override failed authentication, failed authorization, or a schema-owner restriction.
12. **Confidentiality:** diagnostic and history views must redact fields according to classification policy.
13. **No success by omission:** every denied or invalid operation must produce an observable rejection/authorization/validation result, or a documented exception at the relevant API boundary.
14. **No cross-test state:** a test case must not pass because a previous case left behind a route, journal, schema registration, subscription, or global setting.

These invariants are the stable behavioral foundation. Implementation details may change while the invariants remain true.

## 4. Event contract and schema fixture

The test must define a small, purpose-built event type with a stable schema descriptor. The fixture should be intentionally simple so that failures identify routing or authorization behavior rather than unrelated serialization complexity.

The schema fixture must define, as applicable:

- Stable event name and schema owner.
- Explicit schema version.
- Compatibility policy.
- Data classification.
- Maximum payload size.
- Durable/retention/deletion metadata where the route contract relies on it.
- Named fields with types and classifications.
- Permitted consumer identities where the schema contract uses them.
- Maximum context size.
- A deterministic payload validator.

The fixture must include at least one valid payload and one invalid payload. Invalid values must be rejected before consumer delivery, and the test must verify that the consumer was not invoked.

Schema tests must distinguish these conditions:

- Event type is not registered.
- Stable event name does not match the registered schema.
- Requested schema version is unsupported.
- Payload validation fails.
- Context metadata exceeds its declared limit.
- Context classification is weaker than the schema classification.
- A route does not permit one or more required schema fields.

The test must not assume that route authorization implies schema validity, or that schema registration alone makes an event routable.

## 5. Routing decision model

### 5.1 Explicit and legacy routes

The contract must distinguish between:

- Explicit, versioned route rules.
- Legacy channel registration.
- The opt-in local unregistered-route fallback.
- Sensitive or distributed delivery that requires explicit scoped rules.

Required cases:

- No route is registered: deny.
- A matching explicit route exists: allow only when every required scope and policy condition matches.
- A legacy channel route matches an ordinary local event: allow only within its documented compatibility boundary.
- A legacy channel route is used for a sensitive or distributed event: deny.
- Local fallback is disabled: unregistered event is denied.
- Local fallback is enabled: only the documented ordinary local case may be allowed.
- Local fallback is enabled but the event is sensitive or distributed: deny.

A fallback is not a security policy. The test must make that distinction explicit.

### 5.2 Scope matching

The fixture must exercise every supported scope independently and in combination:

- Channel.
- Tenant.
- Workspace.
- Project.
- Partition prefix/key.
- Minimum schema version.
- Maximum schema version.

For each dimension, verify both the matching and non-matching case. In particular, changing one scope field while keeping all other fields identical must not accidentally preserve authorization.

Partition tests must distinguish an exact partition key from a prefix-based rule. Empty or malformed scope values must not be treated as wildcards unless the public contract explicitly defines them that way.

### 5.3 Specificity and conflicts

The contract must prove that:

- A more-specific rule takes precedence over a broader rule.
- A more-specific deny cannot be bypassed by a broader allow.
- Equally specific conflicting rules resolve conservatively.
- Insertion order does not change a decision unless insertion order is explicitly part of the public contract.
- A rule that does not match the full context cannot influence the decision.
- The explanation identifies the effective policy version and a stable, actionable reason.

The test should assert the semantic decision and the documented reason category. It should avoid brittle assertions against incidental prose that is not part of the API contract.

### 5.4 Field-level routing

Field authorization must be tested independently of channel and tenant matching.

Required cases:

- A rule with no permitted-field declaration does not implicitly authorize sensitive fields.
- A rule that permits a subset rejects a request containing a field outside that subset.
- A request containing only permitted fields is allowed.
- Empty field requirements follow the explicitly documented contract.
- Duplicate, malformed, excessive, or otherwise invalid field declarations are rejected at rule validation.
- The schema's field inventory, rather than caller-supplied arbitrary names, is the authority for field-level checks.

The test must ensure that a partial field match never becomes an accidental full authorization.

## 6. Authentication, authorization and ownership

Routing and access control are separate decisions. The test must use a deterministic access-controller fixture that can independently allow or deny authentication and authorization.

The fixture must cover:

- Missing principal subject.
- Missing tenant identity.
- Invalid or absent credentials.
- Authentication failure.
- Authenticated principal with the wrong tenant.
- Authenticated principal with the wrong workspace or project where applicable.
- Consumer identity not permitted by the schema.
- Producer identity not authorized for the operation.
- Subscriber identity not authorized for subscription.
- Schema owner mismatch.
- Authorization request with the wrong operation.
- A route that matches while authorization fails.
- Authorization that succeeds while routing fails.

The test must verify that the EventBus does not treat a caller-provided `authenticated` flag as proof of authentication when the configured security contract requires the access controller to authenticate the principal.

The fixture must not encode accidental coupling between the principal and the event payload. Each authorization decision should be attributable to the request's principal, operation, event identity, channel, schema owner and context.

### 6.1 Producer and subscriber symmetry

Producer and subscriber paths must both be covered. A secure producer must not grant an unrelated subscriber access, and a permitted subscriber must not make an unauthorized producer publish successfully.

Where subscription creation rejects unauthorized consumers through an exception, assert the documented exception type and verify that no usable subscription was created. Where publishing returns an EventResult, assert its status and relevant result fields.

## 7. Classification, privacy and diagnostic redaction

The test must cover the classification boundary, not merely check that a history collection is non-empty.

At minimum, exercise Internal, Confidential and Restricted classifications where those levels are supported by the public contract.

Verify:

- A caller cannot downgrade the effective classification below the registered schema classification.
- Confidential/Restricted publication requires the required schema and access-controller prerequisites.
- Sensitive routing requires explicit route policy.
- A failed authorization does not reach consumers.
- A rejected or failed event does not expose restricted context through history or diagnostics.
- Redaction removes every field designated by policy, not just one representative field.
- Restricted context does not leak tenant, workspace, project, source, producer, idempotency, trace or other protected metadata where the policy requires redaction.
- Redaction does not mutate the original event or the context used for legitimate authorized processing.
- Audit records preserve only the minimum information permitted by the applicable classification policy.

Tests must not print credentials, raw secret material, private payloads or full sensitive contexts to test output. Use synthetic credentials and deterministic sentinel values so accidental leakage can be detected without using real secrets.

## 8. Persistent route-policy contract

Persistent route policies are security configuration, not an optional cache. Their durability and activation semantics must be tested through the public persistence API.

### 8.1 Journal enablement and replay

Verify:

- Empty or invalid journal paths are rejected.
- Persistence cannot be enabled twice on the same router unless the API explicitly supports that lifecycle.
- A valid journal can be opened and replayed.
- Malformed or unexpected records fail restoration.
- Truncated, corrupt or semantically invalid records do not produce a partially trusted active policy.
- Policy versions in the journal obey the monotonic history contract.
- A failed replay leaves the router in a safe, non-permissive state.
- A healthy replay restores the active policy and its audit history.

A failed replay must never be followed by a permissive fallback that hides the failed restoration.

### 8.2 Commit semantics

A policy commit must be an atomic logical change from one complete immutable policy version to another.

The test must verify:

- Stable event-policy identity is non-empty and valid.
- Version is non-zero and strictly newer than the latest committed version.
- Every rule belongs to the committed version.
- The complete rule set is validated before activation.
- Empty or oversized rule sets are rejected according to the public limits.
- A failed durable append does not activate the candidate policy.
- A successful append activates the policy and exposes the new version in decisions.
- Partial in-memory AddRule/RemoveRule mutation cannot bypass the persistent-policy commit boundary once persistence is enabled.
- A type cannot be rebound to a conflicting stable policy identity.

The test must distinguish a failed commit from a committed policy whose later delivery failed. They are different states and must not be conflated.

### 8.3 Monotonic versions and rollback

Normal commits must advance monotonically. Reusing an old version must fail.

Rollback must be explicit and conditional:

- The event type must be bound to the requested stable policy.
- The expected active version must still match.
- The target version must exist.
- The target must be a valid earlier version under the contract.
- A rollback must append a durable audit record before the active policy changes.
- A failed rollback append must not activate the target.
- A successful rollback must restore the target rules and expose the new active version.
- Audit history must preserve both the commit and rollback transitions.
- Restart and replay must preserve the same active version and audit order.

Rollback is not deletion, silent version reuse, or an automatic response to bootstrap failure.

### 8.4 Restart recovery

At least one test must use separate router lifetimes:

1. Create a policy journal.
2. Commit a complete policy version.
3. Commit a later version.
4. Perform an explicit rollback where required by the scenario.
5. Destroy the original router.
6. Construct a new router against the same journal.
7. Replay and bind the expected active policy.
8. Verify allowed and denied decisions against the restored version.
9. Verify audit ordering and version metadata.
10. Verify that an unavailable or mismatched version cannot be bound.

The test must not rely on the original router's in-memory state to prove restart recovery.

## 9. EventBus startup and policy bootstrap

When persistent route policies are required by EventBus configuration, bootstrap is a precondition for entering the Running state and creating dispatch workers.

The test must prove:

- Missing bootstrap callback is rejected.
- Bootstrap callback failure prevents construction or startup according to the public API.
- Journal replay failure prevents startup.
- Stable event identity or expected-version mismatch prevents startup.
- A healthy bootstrap restores and binds the required policy before workers can accept work.
- A sensitive event cannot slip through during the interval between construction and policy restoration.
- Async publication is subject to the same route and authorization boundary as synchronous publication.
- Shutdown after successful bootstrap completes without leaving worker threads or journal handles active.

The test must not use sleeps to guess whether workers have started. Use deterministic barriers, latches, condition variables or observable lifecycle state when concurrency coordination is necessary.

## 10. Decision explanations and failure semantics

The router's explanation API is part of the operational contract. It must provide enough information to diagnose a decision without leaking secrets.

For each representative allow and deny case, verify:

- `allowed` is correct.
- Active policy version is correct when a versioned rule participated.
- The reason is non-empty and belongs to the documented reason category.
- A denial identifies the relevant boundary: no matching route, scope mismatch, field exclusion, missing bootstrap, unhealthy journal, or sensitive-route strictness.
- A successful decision does not disclose private rule contents or credentials.
- A stale or unavailable policy version is never reported as active.

Prefer stable reason codes or typed decision categories if the public API provides them. If the API exposes only a reason string, assert meaningful stable fragments only where the string is deliberately part of the contract. Do not make tests depend on punctuation or incidental wording.

## 11. Test structure and isolation

The test source should be organized into named, independently understandable scenarios rather than one opaque sequence of assertions.

Recommended logical sections:

1. Schema fixture and test helpers.
2. Rule validation and configured limits.
3. Default-deny and local fallback.
4. Legacy versus explicit routing.
5. Tenant/workspace/project/partition isolation.
6. Specificity and conflicting rules.
7. Field-level authorization.
8. Producer authentication and authorization.
9. Subscriber authentication and authorization.
10. Classification and redaction.
11. Persistent journal replay and corruption handling.
12. Commit, monotonic versioning and rollback.
13. Restart recovery.
14. EventBus bootstrap ordering.
15. Synchronous and asynchronous integration.
16. Lifecycle cleanup.

If the source remains a single executable, each section must still have a clear helper or scenario boundary and failure output must identify the scenario. If the suite grows enough to obscure ownership, split tests into focused executables while preserving the stable CTest identity or documenting the migration.

### 11.1 Assertions

- Assertions must remain enabled in test builds.
- Every assertion must verify a meaningful contract.
- Do not place state-changing operations inside `assert(...)`. Execute the operation first, store its result, then assert on the result. This prevents test behavior from disappearing if assertion configuration changes.
- Do not rely on a previous assertion to initialize state required by a later test.
- Verify both the decision and the absence of forbidden side effects.
- For denied publication, assert that the consumer's delivery count did not change.
- For failed subscription, assert that no callback can later execute.
- For failed commit or rollback, assert that the prior active version remains active.
- For failed bootstrap, assert that no worker or event delivery path became available.

### 11.2 Deterministic fixtures

Each scenario must own its data and lifecycle:

- Use distinct event types or resettable isolated instances where appropriate.
- Avoid shared mutable global state.
- Use deterministic principals, tenant IDs, schema names and route rules.
- Use unique temporary directories or filenames per test process and scenario.
- Do not use a single hard-coded journal filename that can collide with parallel CTest runs.
- Use RAII cleanup for temporary files, lock files, subscriptions and EventBus instances.
- Cleanup must run on both success and exception paths.
- Do not make correctness depend on wall-clock timing or arbitrary sleeps.
- Avoid external network services and machine-specific absolute paths.

A test must be repeatable when run alone, as part of the full suite, and concurrently with another test process.

### 11.3 Direct dependencies

The source must include the standard-library headers for the facilities it directly uses, including filesystem, strings, memory, exceptions, chrono and any synchronization utilities. It must not compile only because an unrelated public header happens to include a needed standard header transitively.

The test must use public EventBus headers for public contracts. Private headers may be used only when the explicit purpose is a separately identified white-box test and that dependency is justified.

## 12. Relationship to neighboring EventBus tests

This test owns the route-policy contract. It must coordinate with neighboring tests without duplicating their entire responsibility.

| Neighboring test area | Primary ownership | This test's relationship |
|---|---|---|
| EventCoreTests | Core publish/subscribe and ordinary EventBus behavior | Verify route decision integration only where it affects the routing contract |
| EventSecurityTests | Broader security and principal/access-control behavior | Verify route-specific producer/subscriber authorization boundaries |
| EventSchemaRegistryPersistenceTests | Schema registry persistence and schema lifecycle | Verify schema identity/version prerequisites used by routing |
| EventHistoryTests | History semantics and retention | Verify classification-driven redaction at the routing integration boundary |
| EventAuditStoreTests | Durable audit storage | Verify route-policy commit/rollback audit semantics without duplicating storage internals |
| EventDurabilityTests / EventJournalTests | Journal and durable event behavior | Verify route-policy replay and fail-closed integration, not every journal implementation detail |
| EventConcurrencyTests | Races, concurrent publication and lifecycle stress | Keep this test deterministic and focused; place broad race/stress exploration there |
| DistributedEventTests | Distributed transport and event exchange | Verify that sensitive/distributed publication cannot bypass explicit route policy |

If a neighboring test already proves a lower-level primitive, this test should verify the integration invariant rather than copy every internal edge case. Conversely, the route-specific security boundary must not be omitted merely because a lower-level component has its own tests.

## 13. CMake and CTest integration

The test must remain declared by:

`Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt`

The target must:

- Be built only under the EventBus normal test option.
- Link to `GPlatform::Events`.
- Compile as C++20.
- Receive the selected EventBus sanitizer profile through the shared helper.
- Keep assertions active in supported test configurations.
- Use the compiler-appropriate warning flags.
- Register exactly one stable CTest test name for the executable.
- Avoid introducing test-only dependencies into the production EventBus target.
- Avoid adding a workflow or CI trigger as a side effect of documentation work.

The test must be runnable independently through CTest selection and as part of the EventBus suite.

Example developer commands (run only when explicitly authorized in the implementation task):

```bash
cmake -S . -B build \
  -DGPLATFORM_BUILD_TESTS=ON \
  -DGPLATFORM_EVENTS_BUILD_TESTS=ON

cmake --build build --target EventRoutingContractTests

ctest --test-dir build \
  -R '^GPlatform\\.Events\\.EventRoutingContractTests$' \
  --output-on-failure
```

These commands document the intended local workflow. Their presence in this README does not mean they were executed during this documentation change.

For deeper validation, the test should also be exercised in the supported AddressSanitizer, UndefinedBehaviorSanitizer and (where the platform/toolchain supports it) ThreadSanitizer profiles. Sanitizer availability is a toolchain property; an unsupported profile must fail configuration clearly rather than be silently skipped.

## 14. Required coverage matrix

The following matrix defines the minimum acceptance coverage.

| Area | Required positive case | Required negative case |
|---|---|---|
| Default policy | Explicit matching rule allows | No route denies |
| Local fallback | Ordinary local opt-in succeeds | Sensitive/distributed fallback denied |
| Channel | Matching channel succeeds | Wrong channel denied |
| Tenant | Correct tenant succeeds | Cross-tenant access denied |
| Workspace | Correct workspace succeeds | Wrong workspace denied |
| Project | Correct project succeeds | Wrong project denied |
| Partition | Matching prefix succeeds | Non-matching partition denied |
| Schema range | Supported version succeeds | Out-of-range version denied |
| Specificity | Most-specific rule is applied | Conflicting tie is conservative |
| Fields | All required fields permitted | Any forbidden field denies |
| Authentication | Valid principal authenticates | Invalid principal rejected |
| Authorization | Authorized operation succeeds | Unauthorized operation rejected |
| Consumer identity | Permitted consumer subscribes | Unlisted consumer rejected |
| Classification | Policy-compliant event proceeds | Classification downgrade rejected |
| Redaction | Permitted metadata remains available | Protected metadata is redacted |
| Persistence | Valid journal restores policy | Corrupt/invalid journal fails closed |
| Commit | New complete version activates | Duplicate/older/invalid version rejected |
| Rollback | Explicit audited rollback succeeds | Stale expected version rejected |
| Restart | Restored policy produces same decision | Missing/mismatched version cannot bind |
| Bootstrap | Policy ready before service | Missing/failed bootstrap prevents service |
| Async path | Valid async event follows policy | Invalid async event is rejected before delivery |
| Cleanup | All resources are released | No stale journal, lock or subscription remains |

The matrix must be kept synchronized with the actual scenarios in the test source. A row must not be marked covered merely because a related API is called; the test must assert the required observable outcome.

## 15. Non-goals

This test is not responsible for:

- Re-testing all EventBus queue scheduling and backpressure behavior.
- Proving general callback ordering or subscription cancellation semantics.
- Benchmarking route lookup performance.
- Fuzzing every EventBus binary parser.
- Testing TCP transport, TLS, encryption or peer protocol behavior.
- Proving a global exactly-once delivery guarantee.
- Testing application-specific authorization policy outside the supplied deterministic fixture.
- Validating every EventSchemaRegistry persistence implementation detail.
- Replacing EventSecurityTests, EventJournalTests, EventAuditStoreTests or EventConcurrencyTests.
- Treating a successful route decision as proof of successful consumer side effects.

These concerns belong to their dedicated tests. This file may include a narrow integration assertion when necessary to prove that a routing decision is correctly enforced by EventBus.

## 16. Diagnostics and maintainability

A failure must tell the developer which contract failed and enough context to reproduce it safely.

Test diagnostics should identify:

- Scenario name.
- Event/schema identity using synthetic test identifiers.
- Expected and actual decision category.
- Expected and actual policy version.
- Relevant non-sensitive scope dimension.
- Whether the consumer was invoked.
- Whether the journal operation committed, failed or was replayed.

Diagnostics must not disclose credentials, secret bytes, confidential payloads or unredacted Restricted context.

Avoid a giant `main()` that hides the semantic grouping of scenarios. Prefer small named functions such as `TestDefaultDeny()`, `TestTenantIsolation()`, `TestSpecificityConflicts()`, `TestFieldAllowlist()`, `TestAuthorizationBoundary()`, `TestPolicyRestartRecovery()` and `TestBootstrapBeforeWorkers()`. Names are illustrative; the important requirement is clear responsibility and failure localization.

## 17. Acceptance criteria

The test is considered an adequate routing-contract guard only when all applicable criteria below are satisfied:

1. Every core invariant in Section 3 has a corresponding executable assertion.
2. Every dimension in the scope model is tested for both matching and non-matching behavior.
3. Route matching, schema validation, authentication and authorization are independently distinguishable.
4. Sensitive events cannot use legacy or local fallback routes to bypass explicit policy.
5. Specificity and conflict behavior is deterministic and conservative.
6. Field-level routing cannot authorize fields outside the permitted schema set.
7. Policy commit and rollback are tested across separate router lifetimes.
8. Restart recovery is proven from the journal, not inferred from in-memory state.
9. Required bootstrap failure prevents EventBus from becoming operational.
10. Consumer callbacks are proven not to run for rejected events.
11. Redaction assertions cover all protected metadata relevant to the classification policy.
12. Temporary resources are isolated and cleaned up on every exit path.
13. The test builds and registers through the supported CMake/CTest configuration.
14. The test passes independently and as part of the EventBus test suite on supported platforms.
15. Sanitizer runs are performed where supported and their results are reported accurately.
16. No test depends on unspecified execution order, sleeps, external network access or machine-local paths.
17. Documentation, scenario names, CTest identity and implementation remain synchronized.

A test executable compiling successfully is not sufficient evidence. The contract is protected only when the behavioral assertions execute and pass.

## 18. Change policy

Any change to route matching, scope semantics, specificity, field authorization, policy versioning, rollback, persistence replay, bootstrap order, classification or authorization must update this test and this document in the same change set.

A deliberate contract change must include:

- The reason for the change.
- The old and new externally observable behavior.
- Compatibility and migration impact.
- Updated positive and negative test cases.
- Any affected neighboring test ownership.
- Updated CTest or developer instructions if target behavior changes.

Do not weaken a failing assertion merely to accommodate an implementation regression. First determine whether the intended contract changed. If it did, update the contract explicitly and preserve security invariants.

## 19. Final engineering standard

`EventRoutingContractTests.cpp` must serve as an executable security boundary for EventBus routing. It must prove not only that a valid route can deliver an event, but also that invalid identity, wrong scope, ambiguous policy, missing authorization, incompatible schema, unhealthy persistence, failed bootstrap and sensitive-data exposure are rejected in a predictable and diagnosable way.

The test must remain deterministic, isolated, maintainable, platform-aware and grounded in public contracts. Its strongest guarantee is not the number of assertions it contains, but the fact that every route decision that could cross a trust boundary is governed by an explicit, reproducible and independently verifiable contract.
