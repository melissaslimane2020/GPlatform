#include "GPlatform/Configuration/ConfigurationService.hpp"
#include <thread>
#include "../Persistence/AuthenticatedStoreCapability.hpp"
#include <vector>
#include <limits>
#include <utility>
#include <algorithm>
#include <set>
#include <chrono>
#include <cctype>

namespace GPlatform::Configuration {
namespace {
std::string Key(const ConfigurationPath& path) { return path.ToString(); }
bool IsProtectedSensitivity(ConfigurationSensitivity value) noexcept { return value == ConfigurationSensitivity::Sensitive || value == ConfigurationSensitivity::Confidential; }

bool TryAdvanceRevision(std::uint64_t current, std::uint64_t& next) noexcept {
    if (current == std::numeric_limits<std::uint64_t>::max()) return false;
    next = current + 1;
    return true;
}

class SensitiveSnapshotWiper final {
    ConfigurationSnapshot& snapshot_;
    const ConfigurationSchema& schema_;
public:
    SensitiveSnapshotWiper(ConfigurationSnapshot& snapshot, const ConfigurationSchema& schema)
        : snapshot_(snapshot), schema_(schema) {}
    ~SensitiveSnapshotWiper() {
        for (const auto& key : snapshot_.secret_keys) {
            const auto found = snapshot_.values.find(key);
            if (found != snapshot_.values.end())
                ConfigurationSecretValue::SecureErase(found->second);
        }
        for (const auto& rule : schema_.Rules()) {
            if (!IsProtectedSensitivity(rule.sensitivity)) continue;
            const auto found = snapshot_.values.find(rule.path.ToString());
            if (found != snapshot_.values.end())
                ConfigurationSecretValue::SecureErase(found->second);
        }
    }
};
}

ConfigurationService::ConfigurationService(std::shared_ptr<ConfigurationStore> store)
    : store_(std::move(store)) {}

ConfigurationResult<void> ConfigurationService::Set(
    const ConfigurationPath& path, ConfigurationValue value) {
    if (path.Empty()) {
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::InvalidPath, "Empty configuration path");
    }
    {
        std::lock_guard lock(mutex_);
        if (IsSensitive(path)) {
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Security,
                "Sensitive values must be written through the authorized secret API",
                path.ToString());
        }
    }
    // Concurrent callers may capture the same base revision. Rebase a simple
    // single-key Set after an optimistic revision conflict rather than leaking
    // an avoidable conflict to callers performing independent concurrent writes.
    for (unsigned attempt = 0; attempt < 128; ++attempt) {
        auto transaction = BeginTransaction();
        transaction.Set(Key(path), value);
        auto committed = Commit(transaction);
        if (committed || committed.Error().code != ConfigurationErrorCode::Conflict)
            return committed;
        std::this_thread::yield();
    }
    return ConfigurationResult<void>::Failure(
        ConfigurationErrorCode::Conflict,
        "Configuration Set could not commit after repeated concurrent revision changes",
        path.ToString());
}

ConfigurationTransaction ConfigurationService::BeginTransaction() const {
    std::lock_guard lock(mutex_);
    return ConfigurationTransaction(state_.revision);
}

ConfigurationValue ConfigurationService::Redacted(const ConfigurationValue&) const {
    return ConfigurationValue(std::string("[REDACTED]"));
}

bool ConfigurationService::IsSensitive(const ConfigurationPath& path) const noexcept {
    // Callers hold mutex_; schema_ is mutated only while that lock is held.
    const auto* rule = schema_.Find(path);
    return rule && IsProtectedSensitivity(rule->sensitivity);
}

void ConfigurationService::DispatchEvent(const ConfigurationChangedEvent& event) {
    const auto watcherResult = watcher_.Notify(event);
    std::function<bool(const ConfigurationChangedEvent&)> publisher;
    {
        std::lock_guard lock(mutex_);
        publisher = event_publisher_;
        if (watcherResult.failed != 0) {
            diagnostics_.watcher_failures += watcherResult.failed;
            diagnostics_.last_error = "configuration_watcher_dispatch_failed";
        }
    }
    if (publisher) {
        bool published = false;
        try { published = publisher(event); } catch (...) { published = false; }
        if (!published) {
            std::lock_guard lock(mutex_);
            ++diagnostics_.watcher_failures;
            diagnostics_.last_error = "configuration_event_bus_publish_failed";
        }
    }
}

ConfigurationResult<void> ConfigurationService::SetEventPublisher(
    std::function<bool(const ConfigurationChangedEvent&)> publisher) {
    if (!publisher)
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,
            "Configuration event publisher cannot be empty");
    std::lock_guard serialLock(commit_serialization_mutex_);
    std::lock_guard lock(mutex_);
    if (production_mode_)
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
            "Configuration event publisher cannot be replaced after production mode is enabled");
    event_publisher_ = std::move(publisher);
    return {};
}

ConfigurationResult<void> ConfigurationService::SetContext(ConfigurationContext context) {
    std::lock_guard serialLock(commit_serialization_mutex_);
    std::lock_guard lock(mutex_);
    if(production_mode_)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
        "Tenant and organization context is immutable after production mode is enabled");
    if (context_.application == context.application &&
        context_.environment == context.environment &&
        context_.profile == context.profile &&
        context_.platform == context.platform &&
        context_.project == context.project &&
        context_.user == context.user &&
        context_.organization == context.organization &&
        context_.device == context.device &&
        context_.workspace == context.workspace &&
        context_.session == context.session &&
        context_.task == context.task &&
        context_.tenant == context.tenant &&
        context_.policy_scope == context.policy_scope &&
        context_.features == context.features) return {};
    if (context_revision_ == std::numeric_limits<std::uint64_t>::max()) {
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::InvalidArgument, "Configuration context revision overflow");
    }
    context_ = std::move(context);
    ++context_revision_;
    return {};
}

ConfigurationResult<void> ConfigurationService::EnableProductionMode() {
    std::lock_guard serialLock(commit_serialization_mutex_);
    std::lock_guard lock(mutex_);
    if (!policy_provider_ || !policy_provider_->IsFailClosed() || !audit_store_ || !audit_store_->IsDurable() ||
        !store_ || !IsTrustedAuthenticatedConfigurationStore(store_.get()) ||
        !backup_repository_ || !backup_repository_->SupportsAuthenticatedIntegrity())
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
            "Production mode requires fail-closed policy, durable audit, authenticated primary storage, and authenticated backup storage");
    auto valid = schema_.ValidateProductionContract();
    if (!valid) return valid;
    production_mode_ = true;
    return {};
}

ConfigurationResult<void> ConfigurationService::SetPolicyProvider(std::shared_ptr<const ConfigurationPolicy> provider) {
    if (!provider) return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,
        "A non-null policy provider is required");
    std::lock_guard serialLock(commit_serialization_mutex_);
    std::lock_guard lock(mutex_);
    if(production_mode_)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
        "Policy provider cannot be replaced after production mode is enabled");
    policy_provider_ = std::move(provider);
    return {};
}

ConfigurationResult<void> ConfigurationService::SetAuditStore(std::shared_ptr<ConfigurationAuditStore> store) {
    if (!store) return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"Audit store cannot be null");
    std::lock_guard lock(mutex_);
    if(production_mode_)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
        "Audit store cannot be replaced after production mode is enabled");
    audit_store_=std::move(store); return {};
}

bool ConfigurationService::RecordAudit(const ConfigurationPrincipal* principal,const std::string& action,
    const std::string& resource,ConfigurationAuditResult result,const std::string& reason,std::uint64_t revision,bool serviceLockHeld) const {
    std::shared_ptr<ConfigurationAuditStore> store;
    if(serviceLockHeld) store=audit_store_;
    else { std::lock_guard lock(mutex_); store=audit_store_; }
    if(!store) { if(serviceLockHeld) return !production_mode_; std::lock_guard lock(mutex_); return !production_mode_; }
    ConfigurationAuditEvent event;
    event.timestamp_unix_ms=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());
    event.principal=principal?principal->subject:"legacy/unknown";
    if(principal){event.organization=principal->organization;event.tenant=principal->tenant;event.correlation_id=principal->correlation_id;}
    event.action=action;event.resource=resource;event.result=result;event.reason=reason;event.revision=revision;
    std::string ignored;return store->Append(event,ignored);
}

ConfigurationResult<std::vector<ConfigurationAuditEvent>> ConfigurationService::QueryAudit(
    const ConfigurationPrincipal& principal,std::uint64_t from,std::uint64_t to,std::size_t limit) const {
    if(!Authorize(principal,ConfigurationPermission::ReadAudit,"$audit")) {
        (void)RecordAudit(&principal,"audit_read","$audit",ConfigurationAuditResult::Denied,"policy_denied",Snapshot().revision);
        return ConfigurationResult<std::vector<ConfigurationAuditEvent>>::Failure(ConfigurationErrorCode::Security,"Audit read denied by policy");
    }
    std::shared_ptr<ConfigurationAuditStore> store;{std::lock_guard lock(mutex_);store=audit_store_;}
    if(!store)return ConfigurationResult<std::vector<ConfigurationAuditEvent>>::Failure(ConfigurationErrorCode::Unsupported,"No audit store is attached");
    std::string error;auto events=store->Query(from,to,limit,error);if(!error.empty())return ConfigurationResult<std::vector<ConfigurationAuditEvent>>::Failure(ConfigurationErrorCode::Io,error);
    return events;
}

ConfigurationResult<std::string> ConfigurationService::ExportAudit(
    const ConfigurationPrincipal& principal,std::uint64_t from,std::uint64_t to) const {
    if(!Authorize(principal,ConfigurationPermission::ExportAudit,"$audit")) {
        (void)RecordAudit(&principal,"audit_export","$audit",ConfigurationAuditResult::Denied,"policy_denied",Snapshot().revision);
        return ConfigurationResult<std::string>::Failure(ConfigurationErrorCode::Security,"Audit export denied by policy");
    }
    std::shared_ptr<ConfigurationAuditStore> store;{std::lock_guard lock(mutex_);store=audit_store_;}
    if(!store)return ConfigurationResult<std::string>::Failure(ConfigurationErrorCode::Unsupported,"No audit store is attached");
    std::string output,error;if(!store->Export(from,to,output,error))return ConfigurationResult<std::string>::Failure(ConfigurationErrorCode::Io,error);
    return output;
}

ConfigurationResult<void> ConfigurationService::PruneAuditBefore(
    const ConfigurationPrincipal& principal,std::uint64_t cutoff) {
    if(!Authorize(principal,ConfigurationPermission::Manage,"$audit")) {
        (void)RecordAudit(&principal,"audit_retention","$audit",ConfigurationAuditResult::Denied,"policy_denied",Snapshot().revision);
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,"Audit retention management denied by policy");
    }
    std::shared_ptr<ConfigurationAuditStore> store;{std::lock_guard lock(mutex_);store=audit_store_;}
    if(!store)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Unsupported,"No audit store is attached");
    std::string error;if(!store->PruneBefore(cutoff,error))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Io,error);
    (void)RecordAudit(&principal,"audit_retention","$audit",ConfigurationAuditResult::Succeeded,"retention_applied",Snapshot().revision);
    return {};
}

bool ConfigurationService::Authorize(const ConfigurationPrincipal& principal,
    ConfigurationPermission permission, const std::string& resource) const {
    std::shared_ptr<const ConfigurationPolicy> policy;
    ConfigurationContext context;
    {
        std::lock_guard lock(mutex_);
        policy = policy_provider_;
        context = context_;
        if (!policy) return false;
    }
    if(principal.subject.empty() || principal.correlation_id.empty()) return false;
    ConfigurationAuthorizationRequest request;
    request.principal = principal;
    request.permission = permission;
    request.context = std::move(context);
    request.resource = resource;
    request.correlation_id = principal.correlation_id;
    return policy->Authorize(request);
}

std::uint64_t ConfigurationService::ContextRevision() const {
    std::lock_guard lock(mutex_);
    return context_revision_;
}

ConfigurationResult<void> ConfigurationService::SetRejectUnknownKeys(bool reject) {
    std::lock_guard serialLock(commit_serialization_mutex_);
    std::lock_guard lock(mutex_);
    if (production_mode_) return ConfigurationResult<void>::Failure(
        ConfigurationErrorCode::Security,"Schema policy cannot be changed after production mode is enabled");
    if (!reject) {
        std::lock_guard lifecycleLock(lifecycle_mutex_);
        if (profile_store_)
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::ValidationFailed,
                "A persistent profile repository requires the configuration schema to remain closed");
    }
    ConfigurationSchema candidate = schema_;
    auto policy = candidate.SetRejectUnknownKeys(reject);
    if (!policy) return policy;
    if (reject) {
        for (const auto& entry : state_.values) {
            auto path = ConfigurationPath::Parse(entry.first);
            if (!path || !candidate.Find(path.Value())) {
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::ValidationFailed,
                    "Cannot enable a closed schema while state contains an unknown key",
                    entry.first);
            }
            auto valid = validator_.ValidateValue(path.Value(), entry.second, candidate, context_);
            if (!valid) return valid;
        }
    }
    schema_ = std::move(candidate);
    return {};
}

ConfigurationResult<void> ConfigurationService::Define(ConfigurationRule rule) {
    std::unique_lock serialLock(commit_serialization_mutex_);
    const auto path = rule.path;
    const auto defaultValue = rule.default_value;
    if (path.Empty()) {
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::InvalidPath, "Schema rule path is empty");
    }
    if (IsProtectedSensitivity(rule.sensitivity) && defaultValue) {
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
            "Sensitive configuration values cannot have plaintext schema defaults", path.ToString());
    }

    ConfigurationSchema candidateSchema;
    ConfigurationSnapshot candidateState;
    std::unique_ptr<SensitiveSnapshotWiper> candidateWiper;
    std::optional<ConfigurationChangedEvent> defaultEvent;
    ConfigurationApplyChangeSet changeSet;
    {
        std::lock_guard lock(mutex_);
        if(production_mode_)return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Security,"Schema definitions are immutable after production mode is enabled",path.ToString());
        std::uint64_t nextRevision = state_.revision;
        if (defaultValue && !TryAdvanceRevision(state_.revision, nextRevision)) {
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::InvalidArgument,
                "Configuration revision overflow while defining a default", path.ToString());
        }

        candidateSchema = schema_;
        auto added = candidateSchema.AddRule(std::move(rule));
        if (!added) return added;
        if (production_mode_) {
            auto productionContract = candidateSchema.ValidateProductionContract();
            if (!productionContract) return productionContract;
        }

        candidateState = state_;
        candidateWiper = std::make_unique<SensitiveSnapshotWiper>(candidateState, candidateSchema);
        const auto key = Key(path);
        const auto existing = candidateState.values.find(key);
        if (existing != candidateState.values.end()) {
            const auto* addedRule = candidateSchema.Find(path);
            if (addedRule && IsProtectedSensitivity(addedRule->sensitivity)) {
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::Security,
                    "A populated public value cannot be reclassified as sensitive; migrate it through the secret API first",
                    key);
            }
        }

        if (defaultValue) {
            ConfigurationValue previous = existing == candidateState.values.end()
                ? ConfigurationValue{} : existing->second;
            candidateState.values.insert_or_assign(key, *defaultValue);
            candidateState.value_sources.insert_or_assign(key, "runtime");
            candidateState.revision = nextRevision;
            defaultEvent.emplace(ConfigurationChangedEvent{
                key, std::move(previous), *defaultValue, nextRevision,
                ConfigurationChangeOperation::Set});

            auto makePublicSnapshot = [&](const ConfigurationSnapshot& source) {
                ConfigurationSnapshot visible;
                visible.revision = source.revision;
                visible.format_version = source.format_version;
                visible.active_profile = source.active_profile;
                visible.value_sources = source.value_sources;
                for (const auto& [snapshotKey, value] : source.values) {
                    const auto parsed = ConfigurationPath::Parse(snapshotKey);
                    const auto* snapshotRule = parsed ? candidateSchema.Find(parsed.Value()) : nullptr;
                    visible.values.emplace(snapshotKey,
                        snapshotRule && IsProtectedSensitivity(snapshotRule->sensitivity)
                            ? Redacted(value) : value);
                }
                return visible;
            };
            changeSet.before = makePublicSnapshot(state_);
            changeSet.proposed = makePublicSnapshot(candidateState);
            changeSet.before_revision = state_.revision;
            changeSet.target_revision = candidateState.revision;
            changeSet.changed_keys.push_back(key);
        }

        auto valid = validator_.Validate(candidateState.values, candidateSchema, context_);
        if (!valid) return valid;
    }

    std::optional<ConfigurationApplyTicket> applyTicket;
    if (defaultEvent) {
        const auto applyStarted = std::chrono::steady_clock::now();
        auto staged = apply_coordinator_.Stage(changeSet);
        const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - applyStarted).count();
        {
            std::lock_guard lock(mutex_);
            diagnostics_.last_apply_duration_microseconds =
                static_cast<std::uint64_t>(std::max<std::int64_t>(0, elapsed));
            if (!staged) {
                ++diagnostics_.apply_failures;
                diagnostics_.last_error = "configuration_define_apply_failed";
            }
        }
        if (!staged) return staged.Error();
        applyTicket.emplace(std::move(staged.Value()));
    }

    {
        std::lock_guard lock(mutex_);
        // commit_serialization_mutex_ has prevented every competing state/schema
        // writer since the candidate was captured above.
        for (const auto& existingRule : schema_.Rules()) {
            if (!IsProtectedSensitivity(existingRule.sensitivity)) continue;
            const auto oldSecret = state_.values.find(existingRule.path.ToString());
            if (oldSecret != state_.values.end())
                ConfigurationSecretValue::SecureErase(oldSecret->second);
        }
        schema_ = std::move(candidateSchema);
        state_ = std::move(candidateState);
        if (defaultEvent) dirty_ = true;
        diagnostics_.key_count = state_.values.size();
    }

    if (applyTicket) {
        applyTicket->Commit();
        const auto result = apply_coordinator_.LastResult();
        defaultEvent->application_state = ConfigurationApplyState::Applied;
        defaultEvent->application_results = result.consumers;
    }
    candidateWiper.reset();
    serialLock.unlock();
    if (defaultEvent) DispatchEvent(*defaultEvent);
    return {};
}

void ConfigurationService::SetSecretAuthorizer(ConfigurationSecretAuthorizer authorizer) {
    std::lock_guard lock(mutex_);
    if (production_mode_ || policy_provider_) return;
    secret_authorizer_ = std::move(authorizer);
}

std::optional<ConfigurationValue> ConfigurationService::Get(const ConfigurationPath& path) const {
    if (path.Empty()) return std::nullopt;
    std::lock_guard lock(mutex_);
    const auto found = state_.values.find(Key(path));
    if (found == state_.values.end()) return std::nullopt;
    return IsSensitive(path) ? Redacted(found->second) : found->second;
}

ConfigurationResult<ConfigurationValue> ConfigurationService::GetAuthorized(
    const ConfigurationPath& path, const ConfigurationPrincipal& principal) const {
    if (path.Empty()) return ConfigurationResult<ConfigurationValue>::Failure(
        ConfigurationErrorCode::InvalidPath, "Empty configuration path");
    bool sensitive = false;
    {
        std::lock_guard lock(mutex_);
        sensitive = IsSensitive(path);
    }
    if (sensitive) return ConfigurationResult<ConfigurationValue>::Failure(
        ConfigurationErrorCode::Security, "Sensitive values require the dedicated secret-read API",
        path.ToString());
    if (!Authorize(principal, ConfigurationPermission::Read, path.ToString())) {
        (void)RecordAudit(&principal, "read", path.ToString(), ConfigurationAuditResult::Denied,
            "policy_denied", Snapshot().revision);
        return ConfigurationResult<ConfigurationValue>::Failure(
            ConfigurationErrorCode::Security, "Configuration read denied by policy", path.ToString());
    }
    ConfigurationValue value;
    {
        std::lock_guard lock(mutex_);
        const auto found = state_.values.find(Key(path));
        if (found == state_.values.end()) {
            (void)RecordAudit(&principal, "read", path.ToString(), ConfigurationAuditResult::Failed,
                "not_found", state_.revision, true);
            return ConfigurationResult<ConfigurationValue>::Failure(
                ConfigurationErrorCode::NotFound, "Configuration key was not found", path.ToString());
        }
        value = found->second;
    }
    if (!RecordAudit(&principal, "read", path.ToString(), ConfigurationAuditResult::Succeeded,
            "read", Snapshot().revision))
        return ConfigurationResult<ConfigurationValue>::Failure(
            ConfigurationErrorCode::Io, "Audit persistence failed; configuration read was withheld",
            path.ToString());
    return value;
}

ConfigurationResult<void> ConfigurationService::SetSecret(
    const ConfigurationPath& path, ConfigurationValue value, const std::string& principal) {
    if (path.Empty()) return ConfigurationResult<void>::Failure(
        ConfigurationErrorCode::InvalidPath, "Empty configuration path");
    ConfigurationSecretAuthorizer authorizer;
    {
        std::lock_guard lock(mutex_);
        if (policy_provider_ || production_mode_) {
            (void)RecordAudit(nullptr, "secret_write", path.ToString(), ConfigurationAuditResult::Denied,
                "principal_aware_policy_required", state_.revision, true);
            return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
                "Legacy secret access is disabled when policy authorization is configured", path.ToString());
        }
        if (!IsSensitive(path) || principal.empty()) {
            (void)RecordAudit(nullptr, "secret_write", path.ToString(), ConfigurationAuditResult::Denied,
                "invalid_legacy_identity_or_resource", state_.revision, true);
            return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
                "Secret write is not authorized", path.ToString());
        }
        authorizer = secret_authorizer_;
    }
    if (!authorizer || !authorizer(principal, path, ConfigurationSecretOperation::Write)) {
        (void)RecordAudit(nullptr, "secret_write", path.ToString(), ConfigurationAuditResult::Denied,
            "legacy_authorizer_denied", Snapshot().revision);
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Security, "Secret write is not authorized", path.ToString());
    }
    auto transaction = BeginTransaction();
    transaction.Set(Key(path), std::move(value));
    return CommitInternal(transaction, nullptr, true);
}

ConfigurationResult<void> ConfigurationService::SetSecret(
    const ConfigurationPath& path, ConfigurationValue value, const ConfigurationPrincipal& principal) {
    if (path.Empty()) return ConfigurationResult<void>::Failure(
        ConfigurationErrorCode::InvalidPath, "Empty configuration path");
    {
        std::lock_guard lock(mutex_);
        if (!IsSensitive(path)) return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Security, "Secret write requires a sensitive schema rule", path.ToString());
    }
    if (!Authorize(principal, ConfigurationPermission::Write, path.ToString())) {
        (void)RecordAudit(&principal, "secret_write", path.ToString(), ConfigurationAuditResult::Denied,
            "policy_denied", Snapshot().revision);
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Security, "Secret write denied by policy", path.ToString());
    }
    auto transaction = BeginTransaction();
    transaction.Set(Key(path), std::move(value));
    return CommitInternal(transaction, nullptr, true, nullptr, nullptr, &principal);
}

ConfigurationResult<ConfigurationSecretValue> ConfigurationService::GetSecret(
    const ConfigurationPath& path, const std::string& principal) const {
    if (path.Empty()) return ConfigurationResult<ConfigurationSecretValue>::Failure(
        ConfigurationErrorCode::InvalidPath, "Empty configuration path");
    ConfigurationSecretAuthorizer authorizer;
    {
        std::lock_guard lock(mutex_);
        if (policy_provider_ || production_mode_) {
            (void)RecordAudit(nullptr, "secret_read", path.ToString(), ConfigurationAuditResult::Denied,
                "principal_aware_policy_required", state_.revision, true);
            return ConfigurationResult<ConfigurationSecretValue>::Failure(
                ConfigurationErrorCode::Security, "Legacy secret access is disabled when policy authorization is configured",
                path.ToString());
        }
        if (!IsSensitive(path) || principal.empty()) {
            (void)RecordAudit(nullptr, "secret_read", path.ToString(), ConfigurationAuditResult::Denied,
                "invalid_legacy_identity_or_resource", state_.revision, true);
            return ConfigurationResult<ConfigurationSecretValue>::Failure(
                ConfigurationErrorCode::Security, "Secret read is not authorized", path.ToString());
        }
        authorizer = secret_authorizer_;
    }
    if (!authorizer || !authorizer(principal, path, ConfigurationSecretOperation::Read)) {
        (void)RecordAudit(nullptr, "secret_read", path.ToString(), ConfigurationAuditResult::Denied,
            "legacy_authorizer_denied", Snapshot().revision);
        return ConfigurationResult<ConfigurationSecretValue>::Failure(
            ConfigurationErrorCode::Security, "Secret read is not authorized", path.ToString());
    }
    ConfigurationValue copy;
    {
        std::lock_guard lock(mutex_);
        const auto found = state_.values.find(Key(path));
        if (found == state_.values.end()) {
            (void)RecordAudit(nullptr, "secret_read", path.ToString(), ConfigurationAuditResult::Failed,
                "not_found", state_.revision, true);
            return ConfigurationResult<ConfigurationSecretValue>::Failure(
                ConfigurationErrorCode::NotFound, "Secret was not found", path.ToString());
        }
        copy = found->second;
    }
    if (!RecordAudit(nullptr, "secret_read", path.ToString(), ConfigurationAuditResult::Succeeded,
            "read", Snapshot().revision)) {
        ConfigurationSecretValue::SecureErase(copy);
        return ConfigurationResult<ConfigurationSecretValue>::Failure(
            ConfigurationErrorCode::Io, "Audit persistence failed; secret disclosure was withheld",
            path.ToString());
    }
    return ConfigurationSecretValue(std::move(copy));
}

ConfigurationResult<ConfigurationSecretValue> ConfigurationService::GetSecret(
    const ConfigurationPath& path, const ConfigurationPrincipal& principal) const {
    if (path.Empty()) return ConfigurationResult<ConfigurationSecretValue>::Failure(
        ConfigurationErrorCode::InvalidPath, "Empty configuration path");
    {
        std::lock_guard lock(mutex_);
        if (!IsSensitive(path)) return ConfigurationResult<ConfigurationSecretValue>::Failure(
            ConfigurationErrorCode::Security, "Secret read requires a sensitive schema rule", path.ToString());
    }
    if (!Authorize(principal, ConfigurationPermission::RevealSecret, path.ToString())) {
        (void)RecordAudit(&principal, "secret_read", path.ToString(), ConfigurationAuditResult::Denied,
            "policy_denied", Snapshot().revision);
        return ConfigurationResult<ConfigurationSecretValue>::Failure(
            ConfigurationErrorCode::Security, "Secret read denied by policy", path.ToString());
    }
    if (!RecordAudit(&principal, "secret_read", path.ToString(), ConfigurationAuditResult::Allowed,
            "authorized_pending_read", Snapshot().revision))
        return ConfigurationResult<ConfigurationSecretValue>::Failure(
            ConfigurationErrorCode::Io, "Audit persistence failed; secret disclosure was withheld",
            path.ToString());
    ConfigurationValue copy;
    std::uint64_t revision = 0;
    {
        std::lock_guard lock(mutex_);
        const auto found = state_.values.find(Key(path));
        if (found == state_.values.end()) {
            (void)RecordAudit(&principal, "secret_read", path.ToString(), ConfigurationAuditResult::Failed,
                "not_found", state_.revision, true);
            return ConfigurationResult<ConfigurationSecretValue>::Failure(
                ConfigurationErrorCode::NotFound, "Secret was not found", path.ToString());
        }
        copy = found->second;
        revision = state_.revision;
    }
    if (!RecordAudit(&principal, "secret_read", path.ToString(), ConfigurationAuditResult::Succeeded,
            "read", revision)) {
        ConfigurationSecretValue::SecureErase(copy);
        return ConfigurationResult<ConfigurationSecretValue>::Failure(
            ConfigurationErrorCode::Io, "Audit persistence failed; secret disclosure was withheld",
            path.ToString());
    }
    return ConfigurationSecretValue(std::move(copy));
}

ConfigurationResult<void> ConfigurationService::Set(const ConfigurationPath& path, ConfigurationValue value,
    const ConfigurationPrincipal& principal) {
    if (path.Empty()) return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidPath,"Empty configuration path");
    if (!Authorize(principal, ConfigurationPermission::Write, path.ToString())) {
        RecordAudit(&principal,"write",path.ToString(),ConfigurationAuditResult::Denied,"policy_denied",Snapshot().revision);
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,"Configuration write denied by policy",path.ToString());
    }
    bool sensitive=false;
    {std::lock_guard lock(mutex_);sensitive=IsSensitive(path);}
    auto transaction=BeginTransaction();transaction.Set(Key(path),std::move(value));
    return CommitInternal(transaction,nullptr,sensitive,nullptr,nullptr,&principal);
}

ConfigurationResult<void> ConfigurationService::Erase(const ConfigurationPath& path,
    const ConfigurationPrincipal& principal) {
    if (path.Empty()) return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidPath,"Empty configuration path");
    if (!Authorize(principal, ConfigurationPermission::Erase, path.ToString())) {
        RecordAudit(&principal,"erase",path.ToString(),ConfigurationAuditResult::Denied,"policy_denied",Snapshot().revision);
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,"Configuration erase denied by policy",path.ToString());
    }
    {
        std::lock_guard lock(mutex_);
        if (IsSensitive(path)) return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
            "Sensitive values must be erased through the authorized secret API",path.ToString());
    }
    auto transaction=BeginTransaction();transaction.Erase(Key(path));
    return CommitInternal(transaction,nullptr,false,nullptr,nullptr,&principal);
}

ConfigurationResult<void> ConfigurationService::Erase(const ConfigurationPath& path) {
    if (path.Empty()) {
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::InvalidPath, "Empty configuration path");
    }
    {
        std::lock_guard lock(mutex_);
        if (IsSensitive(path)) {
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Security,
                "Sensitive values must be erased through the authorized secret API",
                path.ToString());
        }
    }
    auto transaction = BeginTransaction();
    transaction.Erase(Key(path));
    return Commit(transaction);
}

ConfigurationResult<void> ConfigurationService::EraseSecret(
    const ConfigurationPath& path, const std::string& principal) {
    ConfigurationSecretAuthorizer authorizer;
    {
        std::lock_guard lock(mutex_);
        if (policy_provider_ || production_mode_) {
            (void)RecordAudit(nullptr, "secret_erase", path.ToString(),
                ConfigurationAuditResult::Denied, "principal_aware_policy_required", state_.revision, true);
            return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
                "Secret deletion requires a principal-aware policy API", path.ToString());
        }
        if (!IsSensitive(path) || principal.empty()) {
            (void)RecordAudit(nullptr, "secret_erase", path.ToString(),
                ConfigurationAuditResult::Denied, "invalid_legacy_identity_or_resource", state_.revision, true);
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Security, "Secret erase is not authorized", path.ToString());
        }
        authorizer = secret_authorizer_;
    }
    if (!authorizer || !authorizer(principal, path, ConfigurationSecretOperation::Erase)) {
        (void)RecordAudit(nullptr, "secret_erase", path.ToString(), ConfigurationAuditResult::Denied,
            "legacy_authorizer_denied", Snapshot().revision);
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Security, "Secret erase is not authorized", path.ToString());
    }
    auto transaction = BeginTransaction();
    transaction.Erase(Key(path));
    return CommitInternal(transaction, nullptr, true);
}


ConfigurationResult<void> ConfigurationService::EraseSecret(
    const ConfigurationPath& path, const ConfigurationPrincipal& principal) {
    if (path.Empty()) return ConfigurationResult<void>::Failure(
        ConfigurationErrorCode::InvalidPath, "Empty configuration path");
    {
        std::lock_guard lock(mutex_);
        if (!IsSensitive(path)) return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Security, "Secret erase requires a sensitive schema rule", path.ToString());
    }
    if (!Authorize(principal, ConfigurationPermission::Erase, path.ToString())) {
        (void)RecordAudit(&principal, "secret_erase", path.ToString(), ConfigurationAuditResult::Denied,
            "policy_denied", Snapshot().revision);
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Security, "Secret erase denied by policy", path.ToString());
    }
    auto transaction = BeginTransaction();
    transaction.Erase(Key(path));
    return CommitInternal(transaction, nullptr, true, nullptr, nullptr, &principal);
}


ConfigurationResult<void> ConfigurationService::CommitInternal(
    ConfigurationTransaction& transaction, std::vector<ConfigurationChangedEvent>* deferredEvents,
    bool authorizedSecretWrite, const std::string* profileName,
    const std::vector<std::string>* profileKeys, const ConfigurationPrincipal* principal) {
    std::unique_lock serialLock(commit_serialization_mutex_);
    ConfigurationSnapshot next;
    std::vector<ConfigurationChangedEvent> events;
    std::vector<std::string> nextActiveProfileKeys;
    std::unique_ptr<SensitiveSnapshotWiper> nextWiper;
    ConfigurationApplyChangeSet changeSet;

    {
        std::lock_guard lock(mutex_);
        if (transaction.Committed())
            return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Conflict, "Transaction already committed");
        if (transaction.BaseRevision() != state_.revision)
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Conflict, "Configuration changed after this transaction began");

        bool hasEffectiveWrite = false;
        for (const auto& [key, operation] : transaction.Writes()) {
            auto parsed = ConfigurationPath::Parse(key);
            if (!parsed) return parsed.Error();
            const bool sensitive = IsSensitive(parsed.Value());
            if (principal || policy_provider_ || production_mode_) {
                const auto permission = operation.kind == ConfigurationTransaction::WriteOperation::Kind::Erase
                    ? ConfigurationPermission::Erase : ConfigurationPermission::Write;
                if (!principal || !policy_provider_ || principal->subject.empty() || principal->correlation_id.empty()) {
                    RecordAudit(principal,operation.kind == ConfigurationTransaction::WriteOperation::Kind::Erase ? "erase" : "write",
                        key,ConfigurationAuditResult::Denied,"principal_or_policy_missing",state_.revision,true);
                    return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
                        "Configuration mutation denied: principal or policy provider missing",key);
                }
                ConfigurationAuthorizationRequest request;
                request.principal = *principal;
                request.permission = permission;
                request.context = context_;
                request.resource = key;
                request.correlation_id = principal->correlation_id;
                if (!policy_provider_->Authorize(request)) {
                    RecordAudit(principal,operation.kind == ConfigurationTransaction::WriteOperation::Kind::Erase ? "erase" : "write",
                        key,ConfigurationAuditResult::Denied,"policy_denied",state_.revision,true);
                    return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
                        "Configuration mutation denied by policy",key);
                }
                request.permission=ConfigurationPermission::Apply;
                if(!policy_provider_->Authorize(request)) {
                    RecordAudit(principal,"apply",key,ConfigurationAuditResult::Denied,"apply_policy_denied",state_.revision,true);
                    return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
                        "Configuration apply denied by policy",key);
                }
            }
            if (sensitive && !authorizedSecretWrite)
                return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
                    "Sensitive values require an authorized secret operation", key);
            const auto old = state_.values.find(key);
            const bool erase = operation.kind == ConfigurationTransaction::WriteOperation::Kind::Erase;
            if ((erase && old != state_.values.end()) ||
                (!erase && (old == state_.values.end() || !(old->second == operation.value))))
                hasEffectiveWrite = true;
        }

        bool profileMetadataChanged = false;
        if (profileName) {
            profileMetadataChanged = state_.active_profile != *profileName;
            if (profileKeys) {
                profileMetadataChanged = profileMetadataChanged || active_profile_keys_ != *profileKeys;
                for (const auto& key : *profileKeys) {
                    const auto source = state_.value_sources.find(key);
                    if (source == state_.value_sources.end() || source->second != "profile:" + *profileName) {
                        profileMetadataChanged = true;
                        break;
                    }
                }
            }
        }
        if (!hasEffectiveWrite && !profileMetadataChanged) {
            transaction.MarkCommitted();
            return {};
        }

        std::uint64_t nextRevision{};
        if (!TryAdvanceRevision(state_.revision, nextRevision))
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::InvalidArgument,
                "Configuration revision overflow; transaction was not committed");

        next = state_;
        nextWiper = std::make_unique<SensitiveSnapshotWiper>(next, schema_);
        for (const auto& [key, operation] : transaction.Writes()) {
            auto parsed = ConfigurationPath::Parse(key);
            if (!parsed) return parsed.Error();
            const bool sensitive = IsSensitive(parsed.Value());
            if (sensitive && !authorizedSecretWrite)
                return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
                    "Sensitive values require an authorized secret operation", key);

            const bool erase = operation.kind == ConfigurationTransaction::WriteOperation::Kind::Erase;
            const auto old = next.values.find(key);
            if ((erase && old == next.values.end()) ||
                (!erase && old != next.values.end() && old->second == operation.value))
                continue;

            const auto* rule = schema_.Find(parsed.Value());
            if (rule && rule->mutability == ConfigurationMutability::Immutable &&
                old != next.values.end() && (erase || !(old->second == operation.value)))
                return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
                    "Immutable configuration value cannot be changed or erased", key);
            if (rule && rule->mutability == ConfigurationMutability::StartupOnly &&
                state_.revision != 0 && (erase || old == next.values.end() || !(old->second == operation.value)))
                return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Conflict,
                    "Startup-only configuration cannot change after startup state has advanced", key);

            ConfigurationValue previous = old == next.values.end() ? ConfigurationValue{} : old->second;
            if (erase) {
                if (sensitive && old != next.values.end())
                    ConfigurationSecretValue::SecureErase(old->second);
                next.values.erase(key);
                next.value_sources.erase(key);
            } else {
                if (sensitive && old != next.values.end())
                    ConfigurationSecretValue::SecureErase(old->second);
                next.values.insert_or_assign(key, operation.value);
                next.value_sources.insert_or_assign(key, "runtime");
            }

            const auto changeOperation = erase
                ? ConfigurationChangeOperation::Erase : ConfigurationChangeOperation::Set;
            if (sensitive) {
                events.push_back({key, Redacted(previous),
                    erase ? ConfigurationValue{} : Redacted(operation.value), nextRevision, changeOperation});
                ConfigurationSecretValue::SecureErase(previous);
            } else {
                events.push_back({key, std::move(previous),
                    erase ? ConfigurationValue{} : operation.value, nextRevision, changeOperation});
            }
        }

        if (profileName) {
            next.active_profile = *profileName;
            if (profileKeys) {
                nextActiveProfileKeys = *profileKeys;
                for (const auto& key : *profileKeys)
                    next.value_sources.insert_or_assign(key, "profile:" + *profileName);
            }
        }

        auto valid = validator_.Validate(next.values, schema_, context_);
        if (!valid) {
            ++diagnostics_.rejected_updates;
            diagnostics_.last_error = valid.Error().message;
            return valid;
        }
        next.revision = nextRevision;

        auto publicSnapshot = [&](const ConfigurationSnapshot& source) {
            ConfigurationSnapshot visible;
            visible.revision = source.revision;
            visible.format_version = source.format_version;
            visible.active_profile = source.active_profile;
            visible.value_sources = source.value_sources;
            for (const auto& [key, value] : source.values) {
                const auto parsed = ConfigurationPath::Parse(key);
                visible.values.emplace(key, parsed && IsSensitive(parsed.Value()) ? Redacted(value) : value);
            }
            return visible;
        };
        changeSet.before = publicSnapshot(state_);
        changeSet.proposed = publicSnapshot(next);
        changeSet.before_revision = state_.revision;
        changeSet.target_revision = next.revision;

        std::set<std::string, std::less<>> changed;
        for (const auto& event : events) changed.insert(event.key);
        if (changeSet.before.active_profile != changeSet.proposed.active_profile)
            changed.insert("$active_profile");
        for (const auto& [key, source] : changeSet.proposed.value_sources) {
            const auto oldSource = changeSet.before.value_sources.find(key);
            if (oldSource == changeSet.before.value_sources.end() || oldSource->second != source)
                changed.insert(key);
        }
        for (const auto& [key, source] : changeSet.before.value_sources) {
            (void)source;
            if (changeSet.proposed.value_sources.find(key) == changeSet.proposed.value_sources.end())
                changed.insert(key);
        }
        changeSet.changed_keys.assign(changed.begin(), changed.end());
    }

    // Consumers prepare and stage privately before the service publishes the
    // candidate. A failure rolls staged consumers back and leaves state_ intact.
    const auto applyStarted = std::chrono::steady_clock::now();
    auto stagedResult = apply_coordinator_.Stage(changeSet);
    const auto applyElapsed = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - applyStarted).count();
    if (!stagedResult) {
        std::lock_guard lock(mutex_);
        ++diagnostics_.apply_failures;
        diagnostics_.last_apply_duration_microseconds = static_cast<std::uint64_t>(std::max<std::int64_t>(0, applyElapsed));
        diagnostics_.last_error = "configuration_apply_failed";
        return stagedResult.Error();
    }
    {
        std::lock_guard lock(mutex_);
        diagnostics_.last_apply_duration_microseconds = static_cast<std::uint64_t>(std::max<std::int64_t>(0, applyElapsed));
    }
    auto applyTicket = std::move(stagedResult.Value());

    // Persist an authorization/intent record before publishing the new state.
    // If the audit sink is unavailable, configuration changes are not committed.
    for(const auto& event:events) {
        const auto action=event.operation==ConfigurationChangeOperation::Erase?"erase":"write";
        if(!RecordAudit(principal,action,event.key,ConfigurationAuditResult::Allowed,"authorized_pending_commit",changeSet.target_revision)) {
            std::lock_guard lock(mutex_);
            diagnostics_.last_error="configuration_audit_persistence_failed";
            return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Io,"Audit persistence failed; configuration transaction was not committed",event.key);
        }
    }

    {
        std::lock_guard lock(mutex_);
        if (state_.revision != transaction.BaseRevision())
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Conflict,
                "Configuration changed while consumers were preparing the apply plan");
        for (const auto& rule : schema_.Rules()) {
            if (!IsProtectedSensitivity(rule.sensitivity)) continue;
            const auto oldSecret = state_.values.find(rule.path.ToString());
            if (oldSecret != state_.values.end())
                ConfigurationSecretValue::SecureErase(oldSecret->second);
        }
        state_ = std::move(next);
        dirty_ = true;
        if (profileName && profileKeys)
            active_profile_keys_ = std::move(nextActiveProfileKeys);
        transaction.MarkCommitted();
        diagnostics_.key_count = state_.values.size();
    }

    // Commit is noexcept by contract: all fallible work has completed before
    // the new service snapshot becomes visible.
    applyTicket.Commit();
    const auto completedApply = apply_coordinator_.LastResult();
    for (auto& event : events) {
        event.application_state = ConfigurationApplyState::Applied;
        event.application_results = completedApply.consumers;
    }
    nextWiper.reset();
    serialLock.unlock();

    for(const auto& event:events) (void)RecordAudit(principal,
        event.operation==ConfigurationChangeOperation::Erase?"erase":"write",event.key,
        ConfigurationAuditResult::Succeeded,"committed",event.revision);
    if (deferredEvents) *deferredEvents = std::move(events);
    else for (const auto& event : events) {
        DispatchEvent(event);
    }
    return {};
}

ConfigurationResult<void> ConfigurationService::Commit(ConfigurationTransaction& transaction) {
    return CommitInternal(transaction, nullptr, false);
}

ConfigurationResult<void> ConfigurationService::Commit(
    ConfigurationTransaction& transaction, const ConfigurationPrincipal& principal) {
    return CommitInternal(transaction, nullptr, false, nullptr, nullptr, &principal);
}

ConfigurationResult<void> ConfigurationService::RegisterApplyConsumer(
    std::shared_ptr<ConfigurationApplyConsumer> consumer) {
    return apply_coordinator_.Register(std::move(consumer));
}

bool ConfigurationService::UnregisterApplyConsumer(const std::string& consumerId) {
    return apply_coordinator_.Unregister(consumerId);
}

ConfigurationApplyResult ConfigurationService::LastApplyResult() const {
    return apply_coordinator_.LastResult();
}

bool ConfigurationService::QueueProfileEvents(std::vector<ConfigurationChangedEvent> events) {
    std::lock_guard lock(profile_event_mutex_);
    for (auto& event : events) pending_profile_events_.push_back(std::move(event));
    if (dispatching_profile_events_) return false;
    dispatching_profile_events_ = true;
    return true;
}

void ConfigurationService::DrainProfileEvents() {
    for (;;) {
        std::optional<ConfigurationChangedEvent> event;
        {
            std::lock_guard lock(profile_event_mutex_);
            if (pending_profile_events_.empty()) {
                dispatching_profile_events_ = false;
                return;
            }
            event.emplace(std::move(pending_profile_events_.front()));
            pending_profile_events_.erase(pending_profile_events_.begin());
        }
        DispatchEvent(*event);
    }
}

ConfigurationResult<void> ConfigurationService::RegisterMigration(
    unsigned fromVersion, std::function<ConfigurationResult<void>(ConfigurationSnapshot&)> migration) {
    std::lock_guard lock(lifecycle_mutex_);
    return migrations_.Register(fromVersion, std::move(migration));
}

ConfigurationResult<void> ConfigurationService::SetCurrentFormatVersion(unsigned version) {
    if (version == 0) {
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,
                                                    "Configuration format version must be positive");
    }
    std::lock_guard lock(lifecycle_mutex_);
    if (version < current_format_version_) {
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,
                                                    "Configuration format version cannot move backwards");
    }
    current_format_version_ = version;
    return {};
}

void ConfigurationService::SetProfileAuthorizer(ConfigurationProfileAuthorizer authorizer) {
    std::lock_guard lock(mutex_);
    profile_authorizer_ = std::move(authorizer);
}

ConfigurationResult<void> ConfigurationService::SetBackupRepository(
    std::shared_ptr<ConfigurationBackupRepository> repository) {
    if(!repository)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,
        "A non-null versioned backup repository is required");
    std::lock_guard serialLock(commit_serialization_mutex_);
    std::lock_guard lock(mutex_);
    if(production_mode_)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
        "Backup repository cannot be replaced after production mode is enabled");
    backup_repository_=std::move(repository);backup_revision_.reset();return {};
}

ConfigurationResult<std::vector<ConfigurationBackupRepository::BackupInfo>>
ConfigurationService::ListBackupSnapshots(const ConfigurationPrincipal& principal) {
    if(!Authorize(principal,ConfigurationPermission::Read,"$backup")) {
        (void)RecordAudit(&principal,"backup_list","$backup",ConfigurationAuditResult::Denied,"policy_denied",Snapshot().revision);
        return ConfigurationResult<std::vector<ConfigurationBackupRepository::BackupInfo>>::Failure(
            ConfigurationErrorCode::Security,"Backup history read denied by policy");
    }
    std::shared_ptr<ConfigurationBackupRepository> repository;
    {std::lock_guard lock(mutex_);repository=backup_repository_;}
    if(!repository)return ConfigurationResult<std::vector<ConfigurationBackupRepository::BackupInfo>>::Failure(
        ConfigurationErrorCode::Unsupported,"No versioned backup repository is attached");
    auto result=repository->ListSnapshots();
    (void)RecordAudit(&principal,"backup_list","$backup",
        result?ConfigurationAuditResult::Succeeded:ConfigurationAuditResult::Failed,
        result?"history_read":"history_read_failed",Snapshot().revision);
    return result;
}

ConfigurationResult<ConfigurationBackupRepository::BackupInfo>
ConfigurationService::CreateBackupSnapshot(const ConfigurationPrincipal& principal,std::string reason) {
    if(!Authorize(principal,ConfigurationPermission::Manage,"$backup")) {
        (void)RecordAudit(&principal,"backup_create","$backup",ConfigurationAuditResult::Denied,"policy_denied",Snapshot().revision);
        return ConfigurationResult<ConfigurationBackupRepository::BackupInfo>::Failure(
            ConfigurationErrorCode::Security,"Backup creation denied by policy");
    }
    std::shared_ptr<ConfigurationBackupRepository> repository;ConfigurationSnapshot current;ConfigurationSchema schema;
    {std::lock_guard lock(mutex_);repository=backup_repository_;current=state_;schema=schema_;}
    SensitiveSnapshotWiper currentWiper(current,schema);
    if(!repository)return ConfigurationResult<ConfigurationBackupRepository::BackupInfo>::Failure(
        ConfigurationErrorCode::Unsupported,"No versioned backup repository is attached");
    if(reason.empty())reason="manual_snapshot";
    if(reason.size()>64||!std::all_of(reason.begin(),reason.end(),[](unsigned char ch){
        return std::isalnum(ch)||ch=='_'||ch=='-'||ch=='.';
    }))return ConfigurationResult<ConfigurationBackupRepository::BackupInfo>::Failure(
        ConfigurationErrorCode::InvalidArgument,"Backup reason must be a short non-sensitive audit token");
    auto result=repository->CreateSnapshot(current);
    if(result){std::lock_guard lock(mutex_);if(backup_repository_==repository)backup_revision_=current.revision;}
    (void)RecordAudit(&principal,"backup_create","$backup",
        result?ConfigurationAuditResult::Succeeded:ConfigurationAuditResult::Failed,
        result?reason:"backup_create_failed",current.revision);
    return result;
}

ConfigurationResult<ConfigurationBackupRepository::RestorePreview>
ConfigurationService::PreviewBackupRestore(const std::string& backupId,const ConfigurationPrincipal& principal,
    const std::vector<std::string>& selectedKeys) {
    if(!Authorize(principal,ConfigurationPermission::Manage,"$backup")) {
        (void)RecordAudit(&principal,"backup_restore_preview",backupId,ConfigurationAuditResult::Denied,"policy_denied",Snapshot().revision);
        return ConfigurationResult<ConfigurationBackupRepository::RestorePreview>::Failure(
            ConfigurationErrorCode::Security,"Backup restore preview denied by policy");
    }
    std::shared_ptr<ConfigurationBackupRepository> repository;ConfigurationSnapshot current;ConfigurationSchema schema;
    {std::lock_guard lock(mutex_);repository=backup_repository_;current=state_;schema=schema_;}
    SensitiveSnapshotWiper currentWiper(current,schema);
    if(!repository)return ConfigurationResult<ConfigurationBackupRepository::RestorePreview>::Failure(
        ConfigurationErrorCode::Unsupported,"No versioned backup repository is attached");
    auto result=repository->PreviewRestore(backupId,current,selectedKeys);
    (void)RecordAudit(&principal,"backup_restore_preview",backupId,
        result?ConfigurationAuditResult::Succeeded:ConfigurationAuditResult::Failed,
        result?"preview_created":"preview_failed",current.revision);
    return result;
}

ConfigurationResult<void> ConfigurationService::CommitBackupRestore(
    const std::string& previewId,const ConfigurationPrincipal& principal) {
    if(!Authorize(principal,ConfigurationPermission::Manage,"$backup")) {
        (void)RecordAudit(&principal,"backup_restore",previewId,ConfigurationAuditResult::Denied,"policy_denied",Snapshot().revision);
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,"Backup restore denied by policy");
    }
    auto transaction=BeginTransaction();
    std::shared_ptr<ConfigurationBackupRepository> repository;ConfigurationSnapshot current;ConfigurationSchema schema;
    {std::lock_guard lock(mutex_);repository=backup_repository_;current=state_;schema=schema_;}
    SensitiveSnapshotWiper currentWiper(current,schema);
    if(!repository)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Unsupported,
        "No versioned backup repository is attached");
    auto safetySnapshot=repository->CreateSnapshot(current);
    if(!safetySnapshot) {
        (void)RecordAudit(&principal,"backup_restore",previewId,ConfigurationAuditResult::Failed,"safety_snapshot_failed",current.revision);
        return safetySnapshot.Error();
    }
    auto restored=repository->CommitRestore(previewId,current);
    if(!restored) {
        (void)RecordAudit(&principal,"backup_restore",previewId,ConfigurationAuditResult::Failed,"restore_preview_stale_or_invalid",current.revision);
        return restored.Error();
    }
    SensitiveSnapshotWiper restoredWiper(restored.Value(),schema);
    for(const auto& [key,value]:current.values)
        if(!restored.Value().values.contains(key))transaction.Erase(key);
    for(const auto& [key,value]:restored.Value().values) {
        const auto existing=current.values.find(key);
        if(existing==current.values.end()||existing->second!=value)transaction.Set(key,value);
    }
    std::vector<std::string> activeProfileKeys;
    if(!restored.Value().active_profile.empty()) {
        const auto expectedSource="profile:"+restored.Value().active_profile;
        for(const auto& [key,source]:restored.Value().value_sources)
            if(source==expectedSource)activeProfileKeys.push_back(key);
    }
    auto committed=CommitInternal(transaction,nullptr,true,&restored.Value().active_profile,&activeProfileKeys,&principal);
    if(!committed) {
        (void)RecordAudit(&principal,"backup_restore",previewId,ConfigurationAuditResult::Failed,"restore_apply_failed",current.revision);
        return committed;
    }
    {std::lock_guard lock(mutex_);if(backup_repository_==repository)backup_revision_=current.revision;}
    (void)RecordAudit(&principal,"backup_restore",previewId,ConfigurationAuditResult::Succeeded,"restore_applied_dirty",Snapshot().revision);
    return {};
}

ConfigurationResult<void> ConfigurationService::AttachProfileStore(
    std::shared_ptr<ConfigurationProfileStore> store) {
    if (!store) return ConfigurationResult<void>::Failure(
        ConfigurationErrorCode::InvalidArgument, "Profile store cannot be null");
    ConfigurationSchema schema;
    ConfigurationContext context;
    {
        std::lock_guard lock(mutex_);
        if(production_mode_)return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Security,"Profile store cannot be attached after production mode is enabled");
        schema = schema_;
        context = context_;
    }
    auto loaded = store->Load(schema, context);
    if (!loaded) return loaded;
    {
        std::lock_guard lifecycleLock(lifecycle_mutex_);
        profile_store_ = store;
    }
    std::string activeName;
    {
        std::lock_guard lock(mutex_);
        activeName = state_.active_profile;
        schema = schema_;
        context = context_;
    }
    if (!activeName.empty()) {
        auto active = store->Resolve(activeName, schema, context);
        if (active) {
            std::vector<std::string> keys;
            for (const auto& [key, value] : active.Value()) { (void)value; keys.push_back(key); }
            std::lock_guard lock(mutex_);
            if (state_.active_profile == activeName)
                active_profile_keys_ = std::move(keys);
        }
    }
    return {};
}

ConfigurationResult<ConfigurationProfileStore::ImportPreview> ConfigurationService::PreviewProfileImport(
    const std::filesystem::path& path,std::string name,const ConfigurationPrincipal& principal,ConfigurationScope scope) {
    if(!Authorize(principal,ConfigurationPermission::Import,"$profiles/import")) {
        RecordAudit(&principal,"profile_import_preview","$profiles",ConfigurationAuditResult::Denied,"policy_denied",Snapshot().revision);
        return ConfigurationResult<ConfigurationProfileStore::ImportPreview>::Failure(
            ConfigurationErrorCode::Security,"Profile import preview denied by policy",name);
    }
    std::shared_ptr<ConfigurationProfileStore> store;ConfigurationSchema schema;ConfigurationContext context;
    {std::lock_guard lock(mutex_);schema=schema_;context=context_;}
    {std::lock_guard lock(lifecycle_mutex_);store=profile_store_;}
    if(!store)return ConfigurationResult<ConfigurationProfileStore::ImportPreview>::Failure(
        ConfigurationErrorCode::Unsupported,"No persistent profile store is attached");
    auto preview=store->PreviewLegacyFile(path,std::move(name),schema,context,scope,context.user);
    if(!preview)return preview.Error();
    (void)RecordAudit(&principal,"profile_import_preview","$profiles",ConfigurationAuditResult::Succeeded,"preview_created",Snapshot().revision);
    return preview;
}

ConfigurationResult<void> ConfigurationService::CommitProfileImport(const std::string& previewId,
    std::uint64_t expectedRevision,const ConfigurationPrincipal& principal) {
    if(!Authorize(principal,ConfigurationPermission::Import,"$profiles/import")) {
        RecordAudit(&principal,"profile_import_commit","$profiles",ConfigurationAuditResult::Denied,"policy_denied",Snapshot().revision);
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,"Profile import commit denied by policy",previewId);
    }
    std::shared_ptr<ConfigurationProfileStore> store;ConfigurationSchema schema;ConfigurationContext context;
    {std::lock_guard lock(mutex_);schema=schema_;context=context_;}
    {std::lock_guard lock(lifecycle_mutex_);store=profile_store_;}
    if(!store)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Unsupported,"No persistent profile store is attached");
    auto committed=store->CommitImportPreview(previewId,expectedRevision,schema,context);
    if(!committed) {
        (void)RecordAudit(&principal,"profile_import_commit","$profiles",ConfigurationAuditResult::Failed,
            committed.Error().message,Snapshot().revision);
        return committed;
    }
    (void)RecordAudit(&principal,"profile_import_commit","$profiles",ConfigurationAuditResult::Succeeded,"committed",Snapshot().revision);
    return {};
}

ConfigurationResult<void> ConfigurationService::ImportProfileFile(
    const std::filesystem::path& path, std::string name, ConfigurationScope scope) {
    { std::lock_guard lock(mutex_); if (policy_provider_ || production_mode_) return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,"Profile import requires principal-aware policy authorization"); }

    std::shared_ptr<ConfigurationProfileStore> store;
    ConfigurationSchema schema;
    ConfigurationContext context;
    ConfigurationProfileAuthorizer authorizer;
    {
        std::lock_guard lock(mutex_);
        schema = schema_;
        context = context_;
        authorizer = profile_authorizer_;
    }
    {
        std::lock_guard lock(lifecycle_mutex_);
        store = profile_store_;
    }
    if (!store) return ConfigurationResult<void>::Failure(
        ConfigurationErrorCode::Unsupported, "No persistent profile store is attached");
    ConfigurationProfile requested;
    requested.name = name;
    requested.scope = scope;
    requested.source = "legacy-file:" + path.generic_string();
    requested.owner = context.user;
    if (scope == ConfigurationScope::Project) requested.scope_id = context.project;
    else if (scope == ConfigurationScope::User) requested.scope_id = context.user;
    else if (scope == ConfigurationScope::Organization) requested.scope_id = context.organization;
    if (scope != ConfigurationScope::Global && requested.scope_id.empty())
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Security, "The requested profile scope is not present in the active context", name);
    if (authorizer && !authorizer(requested, ConfigurationProfileOperation::Import, context))
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Security, "Profile import is not authorized", name);
    return store->ImportLegacyFile(path, std::move(name), schema, context, scope, context.user);
}

ConfigurationResult<std::string> ConfigurationService::ExportProfile(const std::string& name) const {
    { std::lock_guard lock(mutex_); if (policy_provider_ || production_mode_) return ConfigurationResult<std::string>::Failure(ConfigurationErrorCode::Security,"Profile export requires principal-aware policy authorization"); }

    std::shared_ptr<ConfigurationProfileStore> store;
    ConfigurationContext context;
    ConfigurationProfileAuthorizer authorizer;
    {
        std::lock_guard lock(mutex_);
        context = context_;
        authorizer = profile_authorizer_;
    }
    {
        std::lock_guard lock(lifecycle_mutex_);
        store = profile_store_;
    }
    if (!store) return ConfigurationResult<std::string>::Failure(
        ConfigurationErrorCode::Unsupported, "No persistent profile store is attached");
    auto profile = store->Find(name);
    if (!profile) return profile.Error();
    const auto& selected = profile.Value();
    const std::string expectedScope = selected.scope == ConfigurationScope::Project ? context.project :
        selected.scope == ConfigurationScope::User ? context.user :
        selected.scope == ConfigurationScope::Organization ? context.organization : std::string{};
    if ((selected.scope == ConfigurationScope::Global && !selected.scope_id.empty()) ||
        (selected.scope != ConfigurationScope::Global && expectedScope != selected.scope_id) ||
        (!authorizer && !selected.owner.empty() && selected.owner != context.user) ||
        (authorizer && !authorizer(selected, ConfigurationProfileOperation::Export, context)))
        return ConfigurationResult<std::string>::Failure(
            ConfigurationErrorCode::Security, "Profile export is not authorized in the active context", name);
    return store->Export(name);
}

ConfigurationResult<std::vector<ConfigurationProfileStore::Change>>
ConfigurationService::CompareProfiles(const std::string& left, const std::string& right) const {
    { std::lock_guard lock(mutex_); if (policy_provider_ || production_mode_) return ConfigurationResult<std::vector<ConfigurationProfileStore::Change>>::Failure(ConfigurationErrorCode::Security,"Profile comparison requires principal-aware policy authorization"); }

    std::shared_ptr<ConfigurationProfileStore> store;
    ConfigurationSchema schema;
    ConfigurationContext context;
    ConfigurationProfileAuthorizer authorizer;
    {
        std::lock_guard lock(mutex_);
        schema = schema_;
        context = context_;
        authorizer = profile_authorizer_;
    }
    {
        std::lock_guard lock(lifecycle_mutex_);
        store = profile_store_;
    }
    if (!store) return ConfigurationResult<std::vector<ConfigurationProfileStore::Change>>::Failure(
        ConfigurationErrorCode::Unsupported, "No persistent profile store is attached");
    for (const auto& name : {left, right}) {
        auto profile = store->Find(name);
        if (!profile) return profile.Error();
        const auto& selected = profile.Value();
        const std::string expectedScope = selected.scope == ConfigurationScope::Project ? context.project :
            selected.scope == ConfigurationScope::User ? context.user :
            selected.scope == ConfigurationScope::Organization ? context.organization : std::string{};
        if ((selected.scope == ConfigurationScope::Global && !selected.scope_id.empty()) ||
            (selected.scope != ConfigurationScope::Global && expectedScope != selected.scope_id) ||
            (!authorizer && !selected.owner.empty() && selected.owner != context.user) ||
            (authorizer && !authorizer(selected, ConfigurationProfileOperation::Compare, context)))
            return ConfigurationResult<std::vector<ConfigurationProfileStore::Change>>::Failure(
                ConfigurationErrorCode::Security, "Profile comparison is not authorized", name);
    }
    return store->Compare(left, right, schema, context);
}

ConfigurationResult<void> ConfigurationService::RegisterProfile(ConfigurationProfile profile) {
    { std::lock_guard lock(mutex_); if (policy_provider_ || production_mode_) return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,"Profile management requires principal-aware policy authorization"); }

    std::shared_ptr<ConfigurationProfileStore> store;
    ConfigurationSchema schema;
    ConfigurationContext context;
    ConfigurationProfileAuthorizer authorizer;
    {
        std::lock_guard lock(mutex_);
        schema = schema_;
        context = context_;
        authorizer = profile_authorizer_;
    }
    {
        std::lock_guard lock(lifecycle_mutex_);
        store = profile_store_;
    }
    const std::string expectedScope = profile.scope == ConfigurationScope::Project ? context.project :
        profile.scope == ConfigurationScope::User ? context.user :
        profile.scope == ConfigurationScope::Organization ? context.organization : std::string{};
    if ((profile.scope == ConfigurationScope::Global && !profile.scope_id.empty()) ||
        (profile.scope != ConfigurationScope::Global && expectedScope != profile.scope_id) ||
        (!profile.owner.empty() && profile.owner != context.user) ||
        (authorizer && !authorizer(profile, ConfigurationProfileOperation::Modify, context)))
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Security, "Profile modification is not authorized in the active context", profile.name);
    if (store) {
        auto persisted = store->Put(profile, schema, context);
        if (!persisted) return persisted;
    }
    std::lock_guard lock(lifecycle_mutex_);
    return profiles_.Put(std::move(profile));
}

ConfigurationResult<void> ConfigurationService::ActivateProfile(const std::string& name) {
    { std::lock_guard lock(mutex_); if (policy_provider_ || production_mode_) return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,"Profile activation requires principal-aware policy authorization"); }

    std::unique_lock activationLock(profile_activation_mutex_);
    ConfigurationProfile selected;
    std::shared_ptr<ConfigurationProfileStore> persistentStore;
    ConfigurationSchema schema;
    ConfigurationContext context;
    ConfigurationProfileAuthorizer authorizer;
    {
        std::lock_guard lock(mutex_);
        schema = schema_;
        context = context_;
        authorizer = profile_authorizer_;
    }
    {
        std::lock_guard lifecycleLock(lifecycle_mutex_);
        persistentStore = profile_store_;
        if (!persistentStore) {
            const auto* registered = profiles_.Find(name);
            if (!registered) return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::NotFound, "Configuration profile was not found: " + name);
            selected = *registered;
        }
    }

    if (persistentStore) {
        auto storedProfile = persistentStore->Find(name);
        if (!storedProfile) return storedProfile.Error();
        selected = std::move(storedProfile.Value());
        const std::string expectedScope = selected.scope == ConfigurationScope::Project ? context.project :
            selected.scope == ConfigurationScope::User ? context.user :
            selected.scope == ConfigurationScope::Organization ? context.organization : std::string{};
        if ((selected.scope == ConfigurationScope::Global && !selected.scope_id.empty()) ||
            (selected.scope != ConfigurationScope::Global && expectedScope != selected.scope_id) ||
            (!authorizer && !selected.owner.empty() && selected.owner != context.user) ||
            (authorizer && !authorizer(selected, ConfigurationProfileOperation::Activate, context)))
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Security, "Profile activation is not authorized in the active context", name);
        auto resolved = persistentStore->Resolve(name, schema, context);
        if (!resolved) return resolved.Error();
        selected.values = std::move(resolved.Value());
    } else {
        const std::string expectedScope = selected.scope == ConfigurationScope::Project ? context.project :
            selected.scope == ConfigurationScope::User ? context.user :
            selected.scope == ConfigurationScope::Organization ? context.organization : std::string{};
        if ((selected.scope == ConfigurationScope::Global && !selected.scope_id.empty()) ||
            (selected.scope != ConfigurationScope::Global && expectedScope != selected.scope_id) ||
            (!authorizer && !selected.owner.empty() && selected.owner != context.user) ||
            (authorizer && !authorizer(selected, ConfigurationProfileOperation::Activate, context)))
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Security, "Profile activation is not authorized in the active context", name);
    }

    // Keep the complete key set contributed by the previous profile.
    // A runtime write may change a key's current provenance to "runtime", but
    // that must not make the key survive a later profile switch.
    std::vector<std::string> previousKeys;
    {
        std::lock_guard lock(mutex_);
        previousKeys = active_profile_keys_;
    }

    auto transaction = BeginTransaction();
    for (const auto& key : previousKeys) transaction.Erase(key);
    std::vector<std::string> newKeys;
    newKeys.reserve(selected.values.size());
    for (const auto& [key, value] : selected.values) {
        transaction.Set(key, value);
        newKeys.push_back(key);
    }

    std::vector<ConfigurationChangedEvent> deferredEvents;
    auto committed = CommitInternal(transaction, &deferredEvents, false, &name, &newKeys);
    if (!committed) return committed;

    // CommitInternal published the profile identity and key ownership with the
    // configuration values and provenance under the single state mutex.
    const bool shouldDrainEvents = QueueProfileEvents(std::move(deferredEvents));
    activationLock.unlock();
    if (shouldDrainEvents) DrainProfileEvents();
    return {};
}

ConfigurationResult<void> ConfigurationService::AddProviderLayer(
 std::shared_ptr<const ConfigurationProvider> provider,ConfigurationLayerKind kind,std::string scope,ConfigurationOverridePolicy policy){
 if(!provider||provider->SourceName().find_first_not_of(" \\t\\r\\n")==std::string::npos||scope.empty()||
  (scope!="global"&&!ConfigurationPath::Parse(scope)))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,
  "Provider registration requires an owned provider, stable identity and non-empty scope");
 if(!resolver_.AddLayer(std::move(provider),kind,std::move(scope),policy))return ConfigurationResult<void>::Failure(
  ConfigurationErrorCode::Conflict,"A configuration provider with this identity is already registered");return {};
}
ConfigurationResult<void> ConfigurationService::AddProviderLayer(
 std::shared_ptr<const ConfigurationProvider> provider,int priority,std::string scope){
 if(!provider||provider->SourceName().find_first_not_of(" \\t\\r\\n")==std::string::npos||scope.empty()||
  (scope!="global"&&!ConfigurationPath::Parse(scope)))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,
  "Provider registration requires an owned provider, stable identity and non-empty scope");
 if(!resolver_.AddLayer(std::move(provider),priority,std::move(scope)))return ConfigurationResult<void>::Failure(
  ConfigurationErrorCode::Conflict,"A configuration provider with this identity is already registered");return {};
}

bool ConfigurationService::RemoveProviderLayer(const std::string& identity) {
    return resolver_.RemoveLayer(identity);
}

std::optional<ConfigurationResolution> ConfigurationService::ResolveWithProvenance(const std::string& key) const {
    auto path = ConfigurationPath::Parse(key);
    if (!path) return std::nullopt;

    for (;;) {
        ConfigurationContext context;
        std::uint64_t contextRevision{};
        std::uint64_t schemaRevision{};
        {
            std::lock_guard lock(mutex_);
            context = context_;
            contextRevision = context_revision_;
            schemaRevision = schema_.Revision();
        }

        // Providers run outside the service lock and receive an immutable copy
        // of the application context associated with this resolution attempt.
        auto resolved = resolver_.ResolveWithProvenance(key, context, contextRevision);

        std::lock_guard lock(mutex_);
        // A concurrent schema/context update invalidates this attempt. Resolve
        // again instead of publishing a result computed for stale conditions.
        if (schema_.Revision() != schemaRevision || context_revision_ != contextRevision)
            continue;

        if (resolved) {
            auto valid = validator_.ValidateValue(path.Value(), resolved->value, schema_, context_);
            if (!valid) {
                ++diagnostics_.rejected_updates;
                diagnostics_.last_error = valid.Error().message;
                ConfigurationSecretValue::SecureErase(resolved->value);
                return std::nullopt;
            }
            resolved->schema_revision = schemaRevision;
            resolved->context_revision = contextRevision;
            if (IsSensitive(path.Value())) {
                ConfigurationSecretValue::SecureErase(resolved->value);
                resolved->value = Redacted(ConfigurationValue{});
            }
            return resolved;
        }

        const auto found = state_.values.find(key);
        if (found == state_.values.end()) return std::nullopt;
        auto valid = validator_.ValidateValue(path.Value(), found->second, schema_, context_);
        if (!valid) {
            ++diagnostics_.rejected_updates;
            diagnostics_.last_error = valid.Error().message;
            return std::nullopt;
        }
        const auto source = state_.value_sources.find(key);
        ConfigurationResolution resolution{
            IsSensitive(path.Value()) ? Redacted(found->second) : found->second,
            source == state_.value_sources.end() ? "snapshot:unspecified" : "snapshot:" + source->second,
            schemaRevision, resolver_.Revision(), contextRevision};
        resolution.decision_trace.push_back({
            "configuration_snapshot", ConfigurationLayerKind::Custom, 0,
            ConfigurationOverridePolicy::Overrideable, true, true, true, "selected_snapshot_value"
        });
        return resolution;
    }
}

std::optional<ConfigurationValue> ConfigurationService::Resolve(const std::string& key) const {
    auto resolved = ResolveWithProvenance(key);
    return resolved ? std::optional<ConfigurationValue>(std::move(resolved->value)) : std::nullopt;
}

ConfigurationResult<void> ConfigurationService::Load() {
    std::unique_lock serialLock(commit_serialization_mutex_);
    if (!store_) {
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Unsupported,
                                                    "No configuration store is attached");
    }
    {
        std::lock_guard lock(mutex_);
        ++diagnostics_.load_attempts;
    }
    auto loaded = store_->Load();
    if (!loaded) {
        std::lock_guard lock(mutex_);
        ++diagnostics_.load_failures;
        diagnostics_.last_error = "configuration_load_failed";
        return loaded.Error();
    }

    ConfigurationSnapshot candidate = std::move(loaded.Value());
    ConfigurationSchema schemaSnapshot;
    ConfigurationContext contextSnapshot;
    {
        std::lock_guard lock(mutex_);
        schemaSnapshot = schema_;
        contextSnapshot = context_;
    }
    SensitiveSnapshotWiper candidateWiper(candidate, schemaSnapshot);
    const unsigned loadedFormatVersion = candidate.format_version;
    // Version zero is reserved for pre-service configuration files. The store
    // has already decoded their legacy representation into typed values; start
    // the registered migration chain at the first supported snapshot version.
    if (candidate.format_version == 0) candidate.format_version = 1;
    unsigned targetVersion{};
    ConfigurationMigration migrations;
    {
        std::lock_guard lock(lifecycle_mutex_);
        targetVersion = current_format_version_;
        migrations = migrations_;
    }
    if (candidate.format_version > targetVersion) {
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Unsupported, "Persisted configuration format is newer than this service supports");
    }
    auto migrated = migrations.Migrate(candidate.format_version, targetVersion, candidate);
    if (!migrated) return migrated;
    auto valid = validator_.Validate(candidate.values, schemaSnapshot, contextSnapshot);
    if (!valid) return valid;

    bool secretMetadataNeedsUpgrade = false;
    for (const auto& rule : schemaSnapshot.Rules()) {
        if (!IsProtectedSensitivity(rule.sensitivity)) continue;
        const auto key = Key(rule.path);
        const auto value = candidate.values.find(key);
        if (value == candidate.values.end()) continue;
        if (std::find(candidate.secret_keys.begin(), candidate.secret_keys.end(), key) == candidate.secret_keys.end()) {
            const auto* encoded = std::get_if<std::string>(&value->second.Data());
            if (encoded && (encoded->rfind("gpcs-secret:v1:", 0) == 0 ||
                            encoded->rfind("dpapi:v1:", 0) == 0)) {
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::Security,
                    "Sensitive value has a protected envelope but its secret metadata is missing; refusing ambiguous migration",
                    key);
            }
            candidate.secret_keys.push_back(key);
            secretMetadataNeedsUpgrade = true;
        }
    }
    for (const auto& key : candidate.secret_keys) {
        auto parsed = ConfigurationPath::Parse(key);
        const auto* secretRule = parsed ? schemaSnapshot.Find(parsed.Value()) : nullptr;
        if (!secretRule || !IsProtectedSensitivity(secretRule->sensitivity)) {
            return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
                "Persisted secret metadata does not match a sensitive schema rule", key);
        }
    }
    std::sort(candidate.secret_keys.begin(), candidate.secret_keys.end());
    candidate.secret_keys.erase(std::unique(candidate.secret_keys.begin(), candidate.secret_keys.end()),
                                candidate.secret_keys.end());

    std::vector<std::string> loadedProfileKeys;
    std::shared_ptr<ConfigurationProfileStore> attachedProfiles;
    {
        std::lock_guard lifecycleLock(lifecycle_mutex_);
        attachedProfiles = profile_store_;
    }
    if (!candidate.active_profile.empty() && attachedProfiles) {
        auto resolvedProfile = attachedProfiles->Resolve(candidate.active_profile, schemaSnapshot, contextSnapshot);
        if (resolvedProfile) {
            for (const auto& [key, value] : resolvedProfile.Value()) {
                (void)value;
                loadedProfileKeys.push_back(key);
            }
        }
    }
    if (loadedProfileKeys.empty() && !candidate.active_profile.empty()) {
        const auto expectedSource = "profile:" + candidate.active_profile;
        for (const auto& [key, source] : candidate.value_sources)
            if (source == expectedSource) loadedProfileKeys.push_back(key);
    }

    const bool candidateNeedsPersist = candidate.format_version != loadedFormatVersion ||
        secretMetadataNeedsUpgrade || candidate.secret_rotation_required ||
        candidate.integrity_upgrade_required || candidate.authentication_upgrade_required;
    if (candidateNeedsPersist) {
        std::uint64_t nextRevision{};
        if (!TryAdvanceRevision(candidate.revision, nextRevision))
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::InvalidArgument,
                "Cannot advance revision after migration or integrity upgrade: revision overflow");
        candidate.revision = nextRevision;
        candidate.secret_rotation_required = false;
        candidate.integrity_upgrade_required = false;
        candidate.authentication_upgrade_required = false;
    }

    ConfigurationApplyChangeSet loadChangeSet;
    {
        std::lock_guard lock(mutex_);
        loadChangeSet.before.revision = state_.revision;
        loadChangeSet.before.format_version = state_.format_version;
        loadChangeSet.before.active_profile = state_.active_profile;
        loadChangeSet.before.value_sources = state_.value_sources;
        loadChangeSet.proposed.revision = candidate.revision;
        loadChangeSet.proposed.format_version = candidate.format_version;
        loadChangeSet.proposed.active_profile = candidate.active_profile;
        loadChangeSet.proposed.value_sources = candidate.value_sources;
        auto copyPublicValues = [&](const ConfigurationSnapshot& source, ConfigurationSnapshot& target) {
            for (const auto& [key, value] : source.values) {
                const auto parsed = ConfigurationPath::Parse(key);
                const auto* rule = parsed ? schemaSnapshot.Find(parsed.Value()) : nullptr;
                target.values.emplace(key, rule && IsProtectedSensitivity(rule->sensitivity)
                    ? Redacted(value) : value);
            }
        };
        copyPublicValues(state_, loadChangeSet.before);
        copyPublicValues(candidate, loadChangeSet.proposed);
        loadChangeSet.before_revision = state_.revision;
        loadChangeSet.target_revision = candidate.revision;
        std::set<std::string, std::less<>> changed;
        for (const auto& [key, value] : loadChangeSet.before.values) {
            const auto after = loadChangeSet.proposed.values.find(key);
            if (after == loadChangeSet.proposed.values.end() || !(after->second == value))
                changed.insert(key);
        }
        for (const auto& [key, value] : loadChangeSet.proposed.values) {
            const auto before = loadChangeSet.before.values.find(key);
            if (before == loadChangeSet.before.values.end() || !(before->second == value))
                changed.insert(key);
        }
        for (const auto& [key, source] : loadChangeSet.proposed.value_sources) {
            const auto before = loadChangeSet.before.value_sources.find(key);
            if (before == loadChangeSet.before.value_sources.end() || before->second != source)
                changed.insert(key);
        }
        for (const auto& [key, source] : loadChangeSet.before.value_sources) {
            (void)source;
            if (loadChangeSet.proposed.value_sources.find(key) == loadChangeSet.proposed.value_sources.end())
                changed.insert(key);
        }
        if (loadChangeSet.before.active_profile != loadChangeSet.proposed.active_profile)
            changed.insert("$active_profile");
        loadChangeSet.changed_keys.assign(changed.begin(), changed.end());
    }
    const auto loadApplyStarted = std::chrono::steady_clock::now();
    auto loadApplyResult = apply_coordinator_.Stage(loadChangeSet);
    const auto loadApplyElapsed = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - loadApplyStarted).count();
    if (!loadApplyResult) {
        std::lock_guard lock(mutex_);
        ++diagnostics_.apply_failures;
        diagnostics_.last_apply_duration_microseconds =
            static_cast<std::uint64_t>(std::max<std::int64_t>(0, loadApplyElapsed));
        diagnostics_.last_error = "configuration_load_apply_failed";
        return loadApplyResult.Error();
    }
    {
        std::lock_guard lock(mutex_);
        diagnostics_.last_apply_duration_microseconds =
            static_cast<std::uint64_t>(std::max<std::int64_t>(0, loadApplyElapsed));
    }
    auto loadApplyTicket = std::move(loadApplyResult.Value());

    std::vector<ConfigurationChangedEvent> restoredEvents;
    {
        std::lock_guard lock(mutex_);
        if (schema_.Revision() != schemaSnapshot.Revision()) {
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Conflict,
                "Configuration schema changed while the snapshot was loading; retry the load");
        }
        if (candidate.revision < state_.revision) {
            return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Conflict,
                                                        "Loaded configuration snapshot is older than in-memory state");
        }
        if (candidateNeedsPersist) {
            ++diagnostics_.save_attempts;
            auto persisted = store_->Save(candidate);
            if (!persisted) {
                ++diagnostics_.save_failures;
                diagnostics_.last_error = "configuration_migration_save_failed";
                return persisted;
            }
            diagnostics_.last_saved_revision = candidate.revision;
        }
        for (const auto& rule : schema_.Rules()) {
            if (!IsProtectedSensitivity(rule.sensitivity)) continue;
            const auto oldSecret = state_.values.find(rule.path.ToString());
            if (oldSecret != state_.values.end())
                ConfigurationSecretValue::SecureErase(oldSecret->second);
        }
        // Build the restoration change set from the exact old/new snapshots
        // while both are protected by the same state lock.
        std::vector<std::string> changedKeys;
        changedKeys.reserve(state_.values.size() + candidate.values.size());
        for (const auto& entry : state_.values) changedKeys.push_back(entry.first);
        for (const auto& entry : candidate.values)
            if (state_.values.find(entry.first) == state_.values.end()) changedKeys.push_back(entry.first);
        std::sort(changedKeys.begin(), changedKeys.end());
        changedKeys.erase(std::unique(changedKeys.begin(), changedKeys.end()), changedKeys.end());
        for (const auto& key : changedKeys) {
            const auto before = state_.values.find(key);
            const auto after = candidate.values.find(key);
            if (before != state_.values.end() && after != candidate.values.end() &&
                before->second == after->second) continue;
            const auto parsed = ConfigurationPath::Parse(key);
            const bool sensitive = parsed && IsSensitive(parsed.Value());
            ConfigurationValue oldValue = before == state_.values.end() ? ConfigurationValue{} :
                (sensitive ? Redacted(before->second) : before->second);
            ConfigurationValue newValue = after == candidate.values.end() ? ConfigurationValue{} :
                (sensitive ? Redacted(after->second) : after->second);
            restoredEvents.push_back({key, std::move(oldValue), std::move(newValue),
                candidate.revision, after == candidate.values.end()
                    ? ConfigurationChangeOperation::Erase : ConfigurationChangeOperation::Set});
        }
        state_ = std::move(candidate);
        active_profile_keys_ = std::move(loadedProfileKeys);
        ++diagnostics_.load_successes;
        diagnostics_.last_loaded_revision = state_.revision;
        persisted_revision_ = state_.revision;
        dirty_ = false;
        diagnostics_.key_count = state_.values.size();
    }
    // A restored snapshot becomes visible to consumers only after every
    // registered component has staged successfully.
    loadApplyTicket.Commit();
    const auto completedLoadApply = apply_coordinator_.LastResult();
    for (auto& event : restoredEvents) {
        event.application_state = ConfigurationApplyState::Applied;
        event.application_results = completedLoadApply.consumers;
    }
    // Watcher callbacks execute outside both service locks.
    serialLock.unlock();
    for (const auto& event : restoredEvents) {
        DispatchEvent(event);
    }
    return {};
}

ConfigurationResult<void> ConfigurationService::Save() {
    std::unique_lock serialLock(commit_serialization_mutex_);
    if (!store_) {
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Unsupported,
                                                    "No configuration store is attached");
    }
    ConfigurationSnapshot persisted;
    ConfigurationSchema schemaSnapshot;
    std::shared_ptr<ConfigurationBackupRepository> backupRepository;
    bool needsBackup=false;
    {
        std::lock_guard lock(mutex_);
        persisted = state_;
        schemaSnapshot = schema_;
        backupRepository=backup_repository_;
        needsBackup=backupRepository&&(!backup_revision_||*backup_revision_!=persisted.revision);
    }
    persisted.secret_keys.clear();
    persisted.secret_rotation_required = false;
    for (const auto& rule : schemaSnapshot.Rules()) {
        if (!IsProtectedSensitivity(rule.sensitivity)) continue;
        const auto key = Key(rule.path);
        if (persisted.values.find(key) != persisted.values.end())
            persisted.secret_keys.push_back(key);
    }
    std::sort(persisted.secret_keys.begin(), persisted.secret_keys.end());
    SensitiveSnapshotWiper persistedWiper(persisted, schemaSnapshot);
    const auto savedRevision = persisted.revision;
    {
        std::lock_guard lock(mutex_);
        ++diagnostics_.save_attempts;
    }
    if(needsBackup) {
        auto backup=backupRepository->CreateSnapshot(persisted);
        if(!backup) {
            std::lock_guard lock(mutex_);
            ++diagnostics_.save_failures;
            diagnostics_.last_error="configuration_backup_failed";
            return backup.Error();
        }
        std::lock_guard lock(mutex_);
        backup_revision_=savedRevision;
    }
    auto saved = store_->Save(persisted);
    if (!saved) {
        std::lock_guard lock(mutex_);
        ++diagnostics_.save_failures;
        diagnostics_.last_error = "configuration_save_failed";
        return saved;
    }
    {
        std::lock_guard lock(mutex_);
        if (!persisted_revision_ || savedRevision > *persisted_revision_)
            persisted_revision_ = savedRevision;
        dirty_ = state_.revision != *persisted_revision_;
        diagnostics_.last_saved_revision = savedRevision;
    }
    return {};
}

ConfigurationResult<void> ConfigurationService::Flush() { return Save(); }

bool ConfigurationService::IsDirty() const {
    std::lock_guard lock(mutex_);
    return dirty_;
}

std::optional<std::uint64_t> ConfigurationService::PersistedRevision() const {
    std::lock_guard lock(mutex_);
    return persisted_revision_;
}

ConfigurationResult<std::vector<ConfigurationRule>> ConfigurationService::ListAuthorizedRules(
    const ConfigurationPrincipal& principal) const {
    ConfigurationSchema schema;
    {std::lock_guard lock(mutex_);schema=schema_;}
    std::vector<ConfigurationRule> rules;
    for(auto rule:schema.Rules()) {
        if(!Authorize(principal,ConfigurationPermission::Read,rule.path.ToString()))continue;
        if(rule.sensitivity==ConfigurationSensitivity::Confidential||rule.sensitivity==ConfigurationSensitivity::Sensitive) {
            rule.default_value.reset();
            rule.allowed_values.clear();
        }
        // Nested schema nodes are shared internally; never expose mutable aliases to consumers.
        rule.nested.reset();
        rules.push_back(std::move(rule));
    }
    return rules;
}

ConfigurationSnapshot ConfigurationService::Snapshot() const {
    std::lock_guard lock(mutex_);
    ConfigurationSnapshot visible;
    visible.revision = state_.revision;
    visible.format_version = state_.format_version;
    visible.active_profile = state_.active_profile;
    visible.value_sources = state_.value_sources;
    visible.secret_keys.clear();
    visible.secret_rotation_required = false;

    // Build the public view value-by-value. Copying the complete snapshot and
    // replacing secret values afterwards would create transient plaintext copies.
    for (const auto& [key, value] : state_.values) {
        const auto path = ConfigurationPath::Parse(key);
        if (path && IsSensitive(path.Value()))
            visible.values.emplace(key, Redacted(value));
        else
            visible.values.emplace(key, value);
    }
    return visible;
}

ConfigurationDiagnostics ConfigurationService::Diagnostics() const {
    std::lock_guard lock(mutex_);
    return diagnostics_;
}
}
