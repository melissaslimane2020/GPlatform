#pragma once
#include "ConfigurationContext.hpp"
#include "ConfigurationPath.hpp"
#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include <utility>

namespace GPlatform::Configuration {

enum class ConfigurationPermission {
    Read, Write, Erase, Apply, Import, Export, Manage, RevealSecret, ReadAudit, ExportAudit
};

// Construct principals only from trusted host authentication state; never trust client-supplied role lists.
struct ConfigurationPrincipal {
    std::string subject;
    std::string organization;
    std::string tenant;
    std::string correlation_id;
    std::vector<std::string> roles;
};

struct ConfigurationAuthorizationRequest {
    ConfigurationPrincipal principal;
    ConfigurationPermission permission{ConfigurationPermission::Read};
    ConfigurationContext context;
    std::string resource;
    std::string correlation_id;
};

class ConfigurationPolicy {
    struct FailClosedPolicyTag {};
    bool fail_closed_{false};

    explicit ConfigurationPolicy(FailClosedPolicyTag) noexcept : fail_closed_(true) {}
    friend class RoleBasedConfigurationPolicy;

protected:
    ConfigurationPolicy() noexcept = default;

public:
    virtual ~ConfigurationPolicy() = default;
    // This is deliberately non-virtual: custom providers cannot self-attest as fail-closed.
    // Only the built-in, deny-by-default RBAC policy can construct the trusted capability.
    bool IsFailClosed() const noexcept { return fail_closed_; }
    virtual bool Authorize(const ConfigurationAuthorizationRequest& request) const noexcept = 0;
};

// Deterministic RBAC policy. Deny rules take precedence; unmatched requests deny.
// Resource matching is exact or a dot-delimited prefix ("renderer.*").
class RoleBasedConfigurationPolicy final : public ConfigurationPolicy {
public:
    struct Rule {
        std::string role;
        ConfigurationPermission permission{ConfigurationPermission::Read};
        std::string resource{"*"};
        std::string organization;
        std::string tenant;
        bool allow{false};
    };

    explicit RoleBasedConfigurationPolicy(std::vector<Rule> rules)
        : ConfigurationPolicy(ConfigurationPolicy::FailClosedPolicyTag{}), rules_(std::move(rules)) {}

    bool Authorize(const ConfigurationAuthorizationRequest& request) const noexcept override {
        if (request.principal.subject.empty()) return false;
        if (!request.principal.organization.empty() &&
            request.principal.organization != request.context.organization) return false;
        if (!request.principal.tenant.empty() &&
            request.principal.tenant != request.context.tenant) return false;

        bool allowed = false;
        for (const auto& rule : rules_) {
            if (rule.permission != request.permission) continue;
            if (std::find(request.principal.roles.begin(), request.principal.roles.end(), rule.role)
                == request.principal.roles.end()) continue;
            if (!rule.organization.empty() && rule.organization != request.context.organization) continue;
            if (!rule.tenant.empty() && rule.tenant != request.context.tenant) continue;
            if (!MatchesResource(rule.resource, request.resource)) continue;
            if (!rule.allow) return false;
            allowed = true;
        }
        return allowed;
    }

private:
    static bool MatchesResource(const std::string& pattern, const std::string& resource) noexcept {
        if (pattern == "*") return true;
        if (pattern == resource) return true;
        if (pattern.size() > 2 && pattern.compare(pattern.size() - 2, 2, ".*") == 0) {
            const auto prefix = pattern.substr(0, pattern.size() - 1);
            return resource.compare(0, prefix.size(), prefix) == 0;
        }
        return false;
    }
    std::vector<Rule> rules_;
};

} // namespace GPlatform::Configuration
