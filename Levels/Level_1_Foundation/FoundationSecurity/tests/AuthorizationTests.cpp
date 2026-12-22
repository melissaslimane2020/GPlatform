#include <GPlatform/FoundationSecurity/Authorization.hpp>

#include <cassert>

using namespace GPlatform::FoundationSecurity;

int main() {
    SessionRegistry sessions;
    const auto generation = sessions.Register("session-A");
    assert(generation != 0);

    SecurityPrincipal principal{"alice", "tenant-1", "session-A", generation, true};
    AuthorizationRequest request{"alice", "tenant-1", "asset.read", "project/42/assets/model"};

    AuthorizationPolicy policy;
    auto decision = policy.Evaluate(principal, request, sessions);
    assert(!decision.allowed());
    assert(decision.reason == DecisionReason::NoMatchingAllow);

    policy.AddRule({"allow-project-assets", DecisionEffect::Allow,
                    "alice", "tenant-1", "asset.read", "project/42/assets/"});
    decision = policy.Evaluate(principal, request, sessions);
    assert(decision.allowed());
    assert(decision.policy_id == "allow-project-assets");

    // Explicit deny wins even when an allow rule also matches.
    policy.AddRule({"deny-sensitive", DecisionEffect::Deny,
                    "*", "tenant-1", "asset.read", "project/42/assets/private/"});
    request.resource = "project/42/assets/private/key";
    decision = policy.Evaluate(principal, request, sessions);
    assert(!decision.allowed());
    assert(decision.reason == DecisionReason::ExplicitDeny);
    assert(decision.policy_id == "deny-sensitive");

    request.resource = "project/42/assets/model";
    assert(sessions.Revoke("session-A"));
    decision = policy.Evaluate(principal, request, sessions);
    assert(!decision.allowed());
    assert(decision.reason == DecisionReason::StaleSession);

    // Reusing a session identifier creates a new generation; old contexts stay stale.
    const auto new_generation = sessions.Register("session-A");
    assert(new_generation != generation);
    assert(!sessions.IsCurrent("session-A", generation));
    assert(sessions.IsCurrent("session-A", new_generation));

    principal.session_generation = new_generation;
    principal.authenticated = false;
    decision = policy.Evaluate(principal, request, sessions);
    assert(decision.reason == DecisionReason::Unauthenticated);
}
