#include <GPlatform/FoundationSecurity/Authorization.hpp>
#include <GPlatform/FoundationSecurity/AuditTrail.hpp>

#include <cassert>
#include <atomic>
#include <thread>
#include <vector>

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

    // Audit buffer is bounded, ordered, and safe for concurrent writers.
    AuditTrail audit(256);
    std::vector<std::thread> writers;
    for (int worker = 0; worker < 4; ++worker) {
        writers.emplace_back([&, worker] {
            for (int item = 0; item < 100; ++item) {
                AuditRecord record;
                record.category = "authorization";
                record.subject = "worker-" + std::to_string(worker);
                record.tenant = "tenant-1";
                record.action = "asset.read";
                record.resource = "project/42/assets/model";
                record.outcome = AuditOutcome::Denied;
                record.reason = "concurrency-test";
                assert(audit.Append(std::move(record)));
            }
        });
    }
    for (auto& writer : writers) writer.join();
    const auto records = audit.Snapshot();
    assert(records.size() == 256);
    for (std::size_t i = 1; i < records.size(); ++i)
        assert(records[i - 1].sequence < records[i].sequence);
    assert(audit.NextSequence() == 401);
    assert(!audit.Append(AuditRecord{}));

    // A zero-capacity audit sink fails closed to its caller.
    AuditTrail disabled_audit(0);
    AuditRecord rejected;
    rejected.category = "authentication";
    rejected.action = "login";
    assert(!disabled_audit.Append(std::move(rejected)));

    // Policy replacement and evaluation may proceed concurrently without exposing
    // partially-mutated rule storage to readers.
    principal.authenticated = true;
    std::atomic<bool> policy_readers_ok{true};
    std::vector<std::thread> readers;
    for (int worker = 0; worker < 3; ++worker) {
        readers.emplace_back([&] {
            for (int item = 0; item < 200; ++item) {
                const auto observed = policy.Evaluate(principal, request, sessions);
                if (observed.reason == DecisionReason::InvalidRequest ||
                    observed.reason == DecisionReason::StaleSession)
                    policy_readers_ok.store(false);
            }
        });
    }
    std::thread writer([&] {
        for (int item = 0; item < 200; ++item) {
            policy.AddRule({"concurrent-rule",
                (item % 2 == 0) ? DecisionEffect::Allow : DecisionEffect::Deny,
                "alice", "tenant-1", "asset.read", "project/42/assets/"});
        }
    });
    for (auto& reader : readers) reader.join();
    writer.join();
    assert(policy_readers_ok.load());
    assert(policy.Revision() >= 3);
}
