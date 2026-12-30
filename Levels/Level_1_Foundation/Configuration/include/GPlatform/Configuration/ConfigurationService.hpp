#pragma once
#include "ConfigurationEvents.hpp"
#include "ConfigurationBackupRepository.hpp"
#include "ConfigurationContext.hpp"
#include "ConfigurationAuthorization.hpp"
#include "ConfigurationAudit.hpp"
#include "ConfigurationApply.hpp"
#include "ConfigurationMigration.hpp"
#include "ConfigurationProfileManager.hpp"
#include "ConfigurationProfileStore.hpp"
#include "ConfigurationResolver.hpp"
#include "ConfigurationDiagnostics.hpp"
#include "ConfigurationSchema.hpp"
#include "ConfigurationSecretValue.hpp"
#include "ConfigurationSnapshot.hpp"
#include "ConfigurationStore.hpp"
#include "ConfigurationTransaction.hpp"
#include "ConfigurationValidator.hpp"
#include "ConfigurationWatcher.hpp"
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <cstdint>
#include <functional>
#include <vector>
#include <filesystem>

namespace GPlatform::Configuration {


enum class ConfigurationSecretOperation { Read, Write, Erase };
enum class ConfigurationProfileOperation { Activate, Import, Export, Compare, Modify };
using ConfigurationProfileAuthorizer = std::function<bool(
    const ConfigurationProfile&, ConfigurationProfileOperation, const ConfigurationContext&)>;
using ConfigurationSecretAuthorizer = std::function<bool(
    const std::string& principal, const ConfigurationPath& path,
    ConfigurationSecretOperation operation)>;

class ConfigurationService {
    mutable std::mutex mutex_;
    mutable std::mutex commit_serialization_mutex_;
    ConfigurationApplyCoordinator apply_coordinator_;
    ConfigurationSnapshot state_;
    ConfigurationSchema schema_;
    ConfigurationContext context_;
    std::uint64_t context_revision_{0};
    ConfigurationValidator validator_;
    std::shared_ptr<ConfigurationStore> store_;
    ConfigurationWatcher watcher_;
    mutable ConfigurationDiagnostics diagnostics_;
    ConfigurationMigration migrations_;
    ConfigurationProfileManager profiles_;
    std::shared_ptr<ConfigurationProfileStore> profile_store_;
    std::shared_ptr<ConfigurationBackupRepository> backup_repository_;
    std::optional<std::uint64_t> backup_revision_;
    ConfigurationProfileAuthorizer profile_authorizer_;
    ConfigurationResolver resolver_;
    ConfigurationSecretAuthorizer secret_authorizer_;
    std::shared_ptr<const ConfigurationPolicy> policy_provider_;
    std::shared_ptr<ConfigurationAuditStore> audit_store_;
    mutable std::mutex lifecycle_mutex_;
    std::mutex profile_activation_mutex_;
    std::mutex profile_event_mutex_;
    std::vector<ConfigurationChangedEvent> pending_profile_events_;
    bool dispatching_profile_events_{false};
    std::function<bool(const ConfigurationChangedEvent&)> event_publisher_;
    // Guarded by mutex_; published atomically with state_.
    std::vector<std::string> active_profile_keys_;
    bool dirty_{false};
    bool production_mode_{false};
    std::optional<std::uint64_t> persisted_revision_;
    unsigned current_format_version_{1};
    ConfigurationResult<void> CommitInternal(
        ConfigurationTransaction&, std::vector<ConfigurationChangedEvent>* deferredEvents,
        bool authorizedSecretWrite = false, const std::string* profileName = nullptr,
        const std::vector<std::string>* profileKeys = nullptr,
        const ConfigurationPrincipal* principal = nullptr);
    bool Authorize(const ConfigurationPrincipal&, ConfigurationPermission, const std::string& resource) const;
    bool RecordAudit(const ConfigurationPrincipal*, const std::string& action, const std::string& resource,
        ConfigurationAuditResult result, const std::string& reason, std::uint64_t revision, bool service_lock_held = false) const;
    bool QueueProfileEvents(std::vector<ConfigurationChangedEvent> events);
    void DrainProfileEvents();
    void DispatchEvent(const ConfigurationChangedEvent& event);
    bool IsSensitive(const ConfigurationPath&) const noexcept;
    ConfigurationValue Redacted(const ConfigurationValue&) const;

public:
    explicit ConfigurationService(std::shared_ptr<ConfigurationStore> store = {});
    ConfigurationResult<void> Define(ConfigurationRule rule);
    ConfigurationResult<void> SetContext(ConfigurationContext context);
    ConfigurationResult<void> SetRejectUnknownKeys(bool reject);
    ConfigurationResult<void> EnableProductionMode();
    ConfigurationResult<void> SetPolicyProvider(std::shared_ptr<const ConfigurationPolicy> provider);
    ConfigurationResult<void> SetAuditStore(std::shared_ptr<ConfigurationAuditStore> store);
    ConfigurationResult<void> SetEventPublisher(std::function<bool(const ConfigurationChangedEvent&)> publisher);
    ConfigurationResult<std::vector<ConfigurationAuditEvent>> QueryAudit(const ConfigurationPrincipal&, std::uint64_t from_unix_ms = 0, std::uint64_t to_unix_ms = 0, std::size_t limit = 1000) const;
    ConfigurationResult<std::string> ExportAudit(const ConfigurationPrincipal&, std::uint64_t from_unix_ms = 0, std::uint64_t to_unix_ms = 0) const;
    ConfigurationResult<void> PruneAuditBefore(const ConfigurationPrincipal&, std::uint64_t cutoff_unix_ms);
    std::uint64_t ContextRevision() const;
    ConfigurationResult<void> Set(const ConfigurationPath&, ConfigurationValue);
    ConfigurationResult<void> Set(const ConfigurationPath&, ConfigurationValue, const ConfigurationPrincipal&);
    ConfigurationResult<void> SetSecret(
        const ConfigurationPath&, ConfigurationValue, const std::string& principal);
    ConfigurationResult<void> SetSecret(
        const ConfigurationPath&, ConfigurationValue, const ConfigurationPrincipal& principal);
    ConfigurationResult<void> Erase(const ConfigurationPath&);
    ConfigurationResult<void> Erase(const ConfigurationPath&, const ConfigurationPrincipal&);
    ConfigurationResult<void> EraseSecret(
        const ConfigurationPath&, const std::string& principal);
    ConfigurationResult<void> EraseSecret(
        const ConfigurationPath&, const ConfigurationPrincipal& principal);
    std::optional<ConfigurationValue> Get(const ConfigurationPath&) const;
    ConfigurationResult<ConfigurationValue> GetAuthorized(const ConfigurationPath&, const ConfigurationPrincipal&) const;
    ConfigurationResult<ConfigurationSecretValue> GetSecret(
        const ConfigurationPath&, const std::string& principal) const;
    ConfigurationResult<ConfigurationSecretValue> GetSecret(
        const ConfigurationPath&, const ConfigurationPrincipal& principal) const;
    void SetSecretAuthorizer(ConfigurationSecretAuthorizer authorizer);
    ConfigurationTransaction BeginTransaction() const;
    ConfigurationResult<void> Commit(ConfigurationTransaction&);
    ConfigurationResult<void> Commit(ConfigurationTransaction&, const ConfigurationPrincipal&);
    ConfigurationResult<void> RegisterApplyConsumer(std::shared_ptr<ConfigurationApplyConsumer> consumer);
    bool UnregisterApplyConsumer(const std::string& consumerId);
    ConfigurationApplyResult LastApplyResult() const;
    ConfigurationResult<void> Load();
    ConfigurationResult<void> RegisterMigration(unsigned from_version,
        std::function<ConfigurationResult<void>(ConfigurationSnapshot&)> migration);
    ConfigurationResult<void> SetCurrentFormatVersion(unsigned version);
    void SetProfileAuthorizer(ConfigurationProfileAuthorizer authorizer);
    ConfigurationResult<void> AttachProfileStore(std::shared_ptr<ConfigurationProfileStore> store);
    ConfigurationResult<void> SetBackupRepository(std::shared_ptr<ConfigurationBackupRepository> repository);
    ConfigurationResult<std::vector<ConfigurationBackupRepository::BackupInfo>> ListBackupSnapshots(
        const ConfigurationPrincipal& principal);
    ConfigurationResult<ConfigurationBackupRepository::BackupInfo> CreateBackupSnapshot(
        const ConfigurationPrincipal& principal,std::string reason = "manual_snapshot");
    ConfigurationResult<ConfigurationBackupRepository::RestorePreview> PreviewBackupRestore(
        const std::string& backupId,const ConfigurationPrincipal& principal,
        const std::vector<std::string>& selectedKeys = {});
    ConfigurationResult<void> CommitBackupRestore(
        const std::string& previewId,const ConfigurationPrincipal& principal);
    ConfigurationResult<ConfigurationProfileStore::ImportPreview> PreviewProfileImport(
        const std::filesystem::path& path, std::string name, const ConfigurationPrincipal& principal,
        ConfigurationScope scope = ConfigurationScope::Global);
    ConfigurationResult<void> CommitProfileImport(const std::string& preview_id, std::uint64_t expected_revision,
        const ConfigurationPrincipal& principal);
    ConfigurationResult<void> ImportProfileFile(const std::filesystem::path& path,
        std::string name, ConfigurationScope scope = ConfigurationScope::Global);
    ConfigurationResult<std::string> ExportProfile(const std::string& name) const;
    ConfigurationResult<std::vector<ConfigurationProfileStore::Change>> CompareProfiles(
        const std::string& left, const std::string& right) const;
    ConfigurationResult<void> RegisterProfile(ConfigurationProfile profile);
    ConfigurationResult<void> ActivateProfile(const std::string& name);
    ConfigurationResult<void> AddProviderLayer(
        std::shared_ptr<const ConfigurationProvider> provider,
        ConfigurationLayerKind kind, std::string scope = "global",
        ConfigurationOverridePolicy overridePolicy = ConfigurationOverridePolicy::Overrideable);
    // Compatibility overload for explicit caller-managed priorities.
    ConfigurationResult<void> AddProviderLayer(
        std::shared_ptr<const ConfigurationProvider> provider,
        int priority = 0, std::string scope = "global");
    bool RemoveProviderLayer(const std::string& identity);
    std::optional<ConfigurationValue> Resolve(const std::string& key) const;
    std::optional<ConfigurationResolution> ResolveWithProvenance(const std::string& key) const;
    // Explicit persistence contract: Commit updates memory; Flush/Save persists a captured revision.
    ConfigurationResult<void> Save();
    ConfigurationResult<void> Flush();
    bool IsDirty() const;
    std::optional<std::uint64_t> PersistedRevision() const;
    ConfigurationSnapshot Snapshot() const;
    ConfigurationResult<std::vector<ConfigurationRule>> ListAuthorizedRules(const ConfigurationPrincipal&) const;
    ConfigurationWatcher& Watcher() noexcept { return watcher_; }
    ConfigurationDiagnostics Diagnostics() const;
};

}
