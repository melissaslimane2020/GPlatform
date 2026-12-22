# FoundationSecurity — Level 1

## Responsibility

FoundationSecurity owns the platform-level security contracts used by Foundation
services: trusted-principal validation, process-local session generation/revocation,
deny-by-default authorization, and a bounded audit buffer. EventBus integration is
provided by `EventBusAccessController`.

## Current implementation

- `Authorization.hpp`
  - `SessionRegistry` serializes registration, generation rotation, revocation,
    active-count reads, and current-session checks with a shared mutex.
  - Re-registering an ID rotates its generation; contexts holding an older
    generation remain invalid.
  - `AuthorizationPolicy` uses immutable evaluation snapshots so rule mutation
    cannot race an evaluation. Duplicate rule IDs replace their prior rule.
  - Explicit deny rules take precedence over all matching allow rules. No matching
    allow, invalid identity, unauthenticated principals, and stale sessions deny.
  - A monotonically increasing policy revision is exposed to consumers.
- `AuditTrail.hpp`
  - Thread-safe bounded process-local audit buffer with ordered sequence numbers.
  - Records authentication/authorization category, subject, tenant, action,
    resource, outcome, and reason.
  - Capacity zero or invalid minimum fields reject an append.
- `EventBusAccessController.hpp`
  - Resolves identity through the host-provided `EventIdentityResolver`; it never
    trusts the EventBus credential field as identity.
  - Validates tenant/subject consistency and current session generation.
  - Maps EventBus operations to explicit authorization actions and checks
    workspace/tenant context before evaluating policy.
  - Optionally writes successful authentication, failed authentication, successful
    authorization, and unauthenticated authorization attempts to `AuditTrail`.
  - Omitting the audit pointer preserves source compatibility but disables auditing.

## Security boundaries and limitations

This is a hardened in-process foundation, not a complete identity provider or
compliance-grade security service. Session and policy state are memory-resident;
there is no durable session store, cross-process revocation, session expiry/refresh,
credential verifier, password/MFA/WebAuthn flow, signed access token, key rotation,
or tamper-evident durable audit sink yet. The bounded audit buffer discards its
oldest records when full; hosts must export records to a protected append-only
store and alert on export failures before claiming compliance retention.

The EventBus adapter currently audits its success paths, identity-provider
authentication failures, and unauthenticated authorization attempts. Other
authorization rejection paths are fail-closed but are not all yet emitted to the
audit buffer. Audit export, mandatory-audit enforcement, and backpressure policy
remain integration work. Do not treat the in-memory buffer as a forensic source
across process restarts.

## Tests

- `GPlatform.FoundationSecurity.Unit`: session generation/revocation,
  deny-by-default, explicit-deny precedence, stale context rejection, bounded
  audit behavior, and concurrent audit writers.
- `GPlatform.FoundationSecurity.EventBusIntegration.FaultInjection`: trusted
  identity resolution, tenant/workspace checks, session revocation between
  authentication and authorization, provider outage, unauthenticated identity,
  policy miss, recovery with a rotated generation, and audit integration.

Tests are registered with CTest; their presence does not imply they have been
compiled or executed in a particular environment.
