#include <GPlatform/FoundationSecurity/EventBusAccessController.hpp>
#include <GPlatform/FoundationSecurity/AuditTrail.hpp>

#include <cassert>
#include <string>

using namespace GPlatform::FoundationSecurity;
using namespace GPlatform::Events;

class FaultInjectingIdentityResolver final : public EventIdentityResolver {
public:
    SecurityPrincipal identity;
    bool unavailable{false};
    bool return_unauthenticated{false};

    bool Resolve(const EventPrincipal& input, SecurityPrincipal& output,
                 std::string& reason) const override {
        if (unavailable) {
            reason = "injected identity-provider outage";
            return false;
        }
        output = identity;
        output.authenticated = !return_unauthenticated;
        if (input.subject != output.subject || input.tenantId != output.tenant) {
            reason = "identity mismatch";
            return false;
        }
        reason.clear();
        return true;
    }
};

int main() {
    SessionRegistry sessions;
    const auto generation = sessions.Register("event-session");
    assert(generation != 0);

    FaultInjectingIdentityResolver identities;
    identities.identity = {"service-A", "tenant-A", "event-session", generation, true};

    AuthorizationPolicy policy;
    policy.AddRule({"allow-publish", DecisionEffect::Allow, "service-A", "tenant-A",
                    "event.publish", "workspace/workspace-A/event/asset.imported/channel/assets"});

    AuditTrail audit(64);
    EventBusAccessController access(identities, sessions, policy, &audit);
    EventPrincipal principal;
    principal.subject = "service-A";
    principal.tenantId = "tenant-A";
    principal.workspaceId = "workspace-A";
    principal.authenticated = false;

    std::string reason;
    assert(access.Authenticate(principal, reason));
    assert(principal.authenticated);

    EventAuthorizationRequest request;
    request.operation = EventOperation::Publish;
    request.principal = principal;
    request.eventType = "asset.imported";
    request.channel = "assets";
    request.context.tenantId = "tenant-A";
    request.context.workspaceId = "workspace-A";
    assert(access.Authorize(request, reason));
    auto audit_records = audit.Snapshot();
    assert(audit_records.size() == 2);
    assert(audit_records[0].outcome == AuditOutcome::Authenticated);
    assert(audit_records[1].outcome == AuditOutcome::Allowed);

    // Fault: identity provider unavailable. Authentication must clear any prior
    // authenticated bit and must not allow stale caller state to bypass resolution.
    identities.unavailable = true;
    principal.authenticated = true;
    assert(!access.Authenticate(principal, reason));
    assert(!principal.authenticated);
    audit_records = audit.Snapshot();
    assert(audit_records.size() == 3);
    assert(audit_records.back().outcome == AuditOutcome::AuthenticationFailed);
    assert(reason.find("outage") != std::string::npos);
    request.principal = principal;
    assert(!access.Authorize(request, reason));

    // Recovery: provider returns, but an unauthenticated identity remains denied.
    identities.unavailable = false;
    identities.return_unauthenticated = true;
    assert(!access.Authenticate(principal, reason));
    assert(!principal.authenticated);

    identities.return_unauthenticated = false;
    assert(access.Authenticate(principal, reason));
    request.principal = principal;

    // Fault: session revoked between authentication and authorization.
    assert(sessions.Revoke("event-session"));
    assert(!access.Authorize(request, reason));
    assert(reason.find("stale") != std::string::npos ||
           reason.find("inactive") != std::string::npos);

    // Recovery with a new session generation: old context must remain invalid.
    const auto replacement = sessions.Register("event-session");
    assert(replacement != generation);
    assert(!access.Authorize(request, reason));

    identities.identity.session_generation = replacement;
    assert(access.Authenticate(principal, reason));
    request.principal = principal;
    assert(access.Authorize(request, reason));

    // Fault: mismatched tenant in event metadata cannot cross tenant boundaries.
    request.context.tenantId = "tenant-B";
    assert(!access.Authorize(request, reason));

    // Fault: no matching policy is a denial, not an availability fallback.
    request.context.tenantId = "tenant-A";
    request.eventType = "unlisted.event";
    assert(!access.Authorize(request, reason));
    audit_records = audit.Snapshot();
    assert(!audit_records.empty());
    assert(audit_records.back().outcome == AuditOutcome::Denied);
}
