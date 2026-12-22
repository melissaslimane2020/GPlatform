#pragma once

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GPlatform::FoundationSecurity {

using Generation = std::uint64_t;

enum class DecisionEffect { Allow, Deny };
enum class DecisionReason {
    Allowed, Unauthenticated, InactiveSession, StaleSession,
    ExplicitDeny, NoMatchingAllow, InvalidRequest
};

struct SecurityPrincipal {
    std::string subject;
    std::string tenant;
    std::string session_id;
    Generation session_generation{0};
    bool authenticated{false};
};

struct AuthorizationRequest {
    std::string subject;
    std::string tenant;
    std::string action;
    std::string resource;
};

struct AuthorizationDecision {
    DecisionEffect effect{DecisionEffect::Deny};
    DecisionReason reason{DecisionReason::NoMatchingAllow};
    std::string policy_id;
    [[nodiscard]] bool allowed() const noexcept { return effect == DecisionEffect::Allow; }
};

struct AuthorizationRule {
    std::string id;
    DecisionEffect effect{DecisionEffect::Deny};
    std::string subject{"*"};
    std::string tenant{"*"};
    std::string action{"*"};
    std::string resource_prefix{"*"};
};

class SessionRegistry final {
public:
    // Registering an existing ID rotates its generation and invalidates old contexts.
    [[nodiscard]] Generation Register(std::string session_id) {
        if (session_id.empty()) return 0;
        std::unique_lock lock(mutex_);
        auto it = Find(session_id);
        if (it == entries_.end()) {
            entries_.push_back({std::move(session_id), 1, true});
            return 1;
        }
        ++it->generation;
        if (it->generation == 0) ++it->generation;
        it->active = true;
        return it->generation;
    }

    [[nodiscard]] bool Revoke(std::string_view session_id) {
        std::unique_lock lock(mutex_);
        auto it = Find(session_id);
        if (it == entries_.end() || !it->active) return false;
        it->active = false;
        return true;
    }

    [[nodiscard]] bool IsCurrent(std::string_view session_id, Generation generation) const {
        if (session_id.empty() || generation == 0) return false;
        std::shared_lock lock(mutex_);
        const auto it = Find(session_id);
        return it != entries_.end() && it->active && it->generation == generation;
    }

    [[nodiscard]] std::size_t ActiveCount() const {
        std::shared_lock lock(mutex_);
        return static_cast<std::size_t>(std::count_if(entries_.begin(), entries_.end(),
            [](const Entry& entry) { return entry.active; }));
    }

private:
    struct Entry { std::string id; Generation generation; bool active; };
    [[nodiscard]] auto Find(std::string_view id) {
        return std::find_if(entries_.begin(), entries_.end(),
            [&](const Entry& e) { return e.id == id; });
    }
    [[nodiscard]] auto Find(std::string_view id) const {
        return std::find_if(entries_.begin(), entries_.end(),
            [&](const Entry& e) { return e.id == id; });
    }
    mutable std::shared_mutex mutex_;
    std::vector<Entry> entries_;
};

class AuthorizationPolicy final {
public:
    // Empty IDs are ignored. Reusing an ID replaces its rule atomically.
    void AddRule(AuthorizationRule rule) {
        if (rule.id.empty()) return;
        std::unique_lock lock(mutex_);
        const auto it = std::find_if(rules_.begin(), rules_.end(),
            [&](const AuthorizationRule& existing) { return existing.id == rule.id; });
        if (it == rules_.end()) rules_.push_back(std::move(rule));
        else *it = std::move(rule);
        ++revision_;
    }

    void Clear() {
        std::unique_lock lock(mutex_);
        if (!rules_.empty()) {
            rules_.clear();
            ++revision_;
        }
    }

    [[nodiscard]] std::uint64_t Revision() const {
        std::shared_lock lock(mutex_);
        return revision_;
    }

    [[nodiscard]] AuthorizationDecision Evaluate(
        const SecurityPrincipal& principal,
        const AuthorizationRequest& request,
        const SessionRegistry& sessions) const {
        if (principal.subject.empty() || request.action.empty() || request.resource.empty())
            return {DecisionEffect::Deny, DecisionReason::InvalidRequest, {}};
        if (!principal.authenticated)
            return {DecisionEffect::Deny, DecisionReason::Unauthenticated, {}};
        if (principal.session_id.empty() || principal.session_generation == 0)
            return {DecisionEffect::Deny, DecisionReason::InactiveSession, {}};
        if (!sessions.IsCurrent(principal.session_id, principal.session_generation))
            return {DecisionEffect::Deny, DecisionReason::StaleSession, {}};
        if (request.subject != principal.subject || request.tenant != principal.tenant)
            return {DecisionEffect::Deny, DecisionReason::InvalidRequest, {}};

        std::vector<AuthorizationRule> snapshot;
        {
            std::shared_lock lock(mutex_);
            snapshot = rules_;
        }
        const AuthorizationRule* allow = nullptr;
        for (const auto& rule : snapshot) {
            if (!Matches(rule, principal, request)) continue;
            if (rule.effect == DecisionEffect::Deny)
                return {DecisionEffect::Deny, DecisionReason::ExplicitDeny, rule.id};
            if (allow == nullptr) allow = &rule;
        }
        if (allow == nullptr)
            return {DecisionEffect::Deny, DecisionReason::NoMatchingAllow, {}};
        return {DecisionEffect::Allow, DecisionReason::Allowed, allow->id};
    }

private:
    static bool Matches(const AuthorizationRule& rule,
                        const SecurityPrincipal& principal,
                        const AuthorizationRequest& request) noexcept {
        const auto equals = [](std::string_view pattern, std::string_view value) {
            return pattern == "*" || pattern == value;
        };
        const bool resource_matches = rule.resource_prefix == "*" ||
            (request.resource.size() >= rule.resource_prefix.size() &&
             request.resource.compare(0, rule.resource_prefix.size(), rule.resource_prefix) == 0);
        return equals(rule.subject, principal.subject) &&
               equals(rule.tenant, principal.tenant) &&
               equals(rule.action, request.action) && resource_matches;
    }

    mutable std::shared_mutex mutex_;
    std::vector<AuthorizationRule> rules_;
    std::uint64_t revision_{0};
};

} // namespace GPlatform::FoundationSecurity
