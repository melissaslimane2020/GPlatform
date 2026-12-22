#pragma once

#include <GPlatform/FoundationSecurity/Authorization.hpp>
#include <GPlatform/Events/EventSecurity.hpp>

#include <string>
#include <string_view>

namespace GPlatform::FoundationSecurity {

// The host authentication/session subsystem is the only trusted source of identity.
// Implementations must not derive identity or privileges from EventPrincipal::credential.
class EventIdentityResolver {
public:
    virtual ~EventIdentityResolver() = default;
    virtual bool Resolve(const Events::EventPrincipal& eventPrincipal,
                         SecurityPrincipal& resolved,
                         std::string& reason) const = 0;
};

// Bridges the shared FoundationSecurity policy into the real EventBus security contract.
// Authentication and authorization remain separate operations and both fail closed.
class EventBusAccessController final : public Events::EventAccessController {
public:
    EventBusAccessController(const EventIdentityResolver& identities,
                             const SessionRegistry& sessions,
                             const AuthorizationPolicy& policy) noexcept
        : identities_(identities), sessions_(sessions), policy_(policy) {}

    bool Authenticate(Events::EventPrincipal& principal,
                      std::string& reason) const override {
        principal.authenticated = false;
        SecurityPrincipal resolved;
        if (!identities_.Resolve(principal, resolved, reason)) {
            if (reason.empty()) reason = "identity resolution failed";
            return false;
        }
        if (!resolved.authenticated) {
            reason = "identity provider did not authenticate the subject";
            return false;
        }
        if (resolved.subject.empty() || resolved.tenant.empty() ||
            resolved.subject != principal.subject || resolved.tenant != principal.tenantId) {
            reason = "resolved identity does not match the EventBus principal";
            return false;
        }
        if (!sessions_.IsCurrent(resolved.session_id, resolved.session_generation)) {
            reason = "security session is inactive or stale";
            return false;
        }
        principal.authenticated = true;
        reason.clear();
        return true;
    }

    bool Authorize(const Events::EventAuthorizationRequest& request,
                   std::string& reason) const override {
        if (!request.principal.authenticated) {
            reason = "EventBus principal has not passed authentication";
            return false;
        }

        SecurityPrincipal resolved;
        if (!identities_.Resolve(request.principal, resolved, reason)) {
            if (reason.empty()) reason = "identity resolution failed";
            return false;
        }
        if (!resolved.authenticated || resolved.subject != request.principal.subject ||
            resolved.tenant != request.principal.tenantId) {
            reason = "trusted identity is unavailable or inconsistent";
            return false;
        }
        if (!sessions_.IsCurrent(resolved.session_id, resolved.session_generation)) {
            reason = "security session is inactive or stale";
            return false;
        }

        const auto action = ActionFor(request.operation);
        if (action.empty()) {
            reason = "unsupported EventBus operation";
            return false;
        }

        const auto& context = request.context;
        if ((!context.tenantId.empty() && context.tenantId != resolved.tenant) ||
            (!context.workspaceId.empty() &&
             !request.principal.workspaceId.empty() &&
             context.workspaceId != request.principal.workspaceId)) {
            reason = "event context tenant or workspace does not match the principal";
            return false;
        }

        const std::string workspace = context.workspaceId.empty()
            ? request.principal.workspaceId : context.workspaceId;
        const std::string resource = "workspace/" + workspace + "/event/" +
            request.eventType + "/channel/" + request.channel;
        const AuthorizationRequest authorization{
            resolved.subject, resolved.tenant, std::string(action), resource
        };
        const auto decision = policy_.Evaluate(resolved, authorization, sessions_);
        if (!decision.allowed()) {
            reason = decision.policy_id.empty()
                ? "authorization denied by default or session state"
                : "authorization denied by policy: " + decision.policy_id;
            return false;
        }
        reason.clear();
        return true;
    }

private:
    static std::string_view ActionFor(Events::EventOperation operation) noexcept {
        using Events::EventOperation;
        switch (operation) {
            case EventOperation::Publish: return "event.publish";
            case EventOperation::Subscribe: return "event.subscribe";
            case EventOperation::Deliver: return "event.deliver";
            case EventOperation::Replay: return "event.replay";
            case EventOperation::Delete: return "event.delete";
            case EventOperation::Manage: return "event.manage";
        }
        return {};
    }

    const EventIdentityResolver& identities_;
    const SessionRegistry& sessions_;
    const AuthorizationPolicy& policy_;
};

} // namespace GPlatform::FoundationSecurity
