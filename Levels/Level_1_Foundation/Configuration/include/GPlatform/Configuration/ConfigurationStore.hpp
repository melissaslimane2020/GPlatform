#pragma once
#include "ConfigurationResult.hpp"
#include "ConfigurationError.hpp"
#include "ConfigurationSnapshot.hpp"
#include <functional>
#include <memory>
#include <string>

namespace GPlatform::Configuration {

class ConfigurationSecretProtector;
class ConfigurationAuthenticator;

struct ConfigurationRecoveryCandidateReport {
    std::string candidate;
    bool accepted{false};
    std::uint64_t revision{};
    ConfigurationErrorCode error_code{ConfigurationErrorCode::None};
    std::string reason;
};

struct ConfigurationRecoveryReport {
    ConfigurationSnapshot snapshot;
    std::string selected_candidate;
    std::string selection_reason;
    std::vector<ConfigurationRecoveryCandidateReport> candidates;
};

enum class ConfigurationSaveStage {
    TemporaryCreated,
    TemporaryWritten,
    TemporaryFlushed,
    BackupCopied,
    BackupFlushed,
    BackupPublished,
    BackupDirectoryFlushed,
    PrimaryReplaced,
    PrimaryDirectoryFlushed
};

using ConfigurationSaveFaultInjector = std::function<bool(ConfigurationSaveStage)>;

// Trusted persistence boundary used by ConfigurationService. Load() returns
// decrypted in-memory snapshots so the service can validate and publish them;
// never expose a store instance or its Load() result to extensions, plugins, or
// other callers that have not passed ConfigurationService secret authorization.
class ConfigurationStore {
    // This capability is deliberately non-virtual. A third-party store cannot
    // self-attest by overriding SupportsAuthenticatedIntegrity().
    bool trusted_authenticated_integrity_capability_{false};
    friend std::shared_ptr<ConfigurationStore> CreateFileConfigurationStore(
        std::string, ConfigurationSaveFaultInjector,
        std::shared_ptr<ConfigurationSecretProtector>,
        std::shared_ptr<ConfigurationAuthenticator>);

public:
    virtual ~ConfigurationStore() = default;
    virtual ConfigurationResult<ConfigurationSnapshot> Load() = 0;
    virtual ConfigurationResult<ConfigurationRecoveryReport> LoadWithReport() {
        auto loaded = Load();
        if (!loaded) return loaded.Error();
        ConfigurationRecoveryReport report;
        report.snapshot = std::move(loaded.Value());
        report.selected_candidate = "store";
        report.selection_reason = "store_default_load";
        report.candidates.push_back({"store", true, report.snapshot.revision,
            ConfigurationErrorCode::None, {}});
        return report;
    }
    virtual ConfigurationResult<void> Save(const ConfigurationSnapshot&) = 0;
    virtual bool RequiresAuthenticatedIntegrity() const noexcept { return false; }
    virtual bool SupportsAuthenticatedIntegrity() const noexcept { return false; }

    // Only CreateFileConfigurationStore can issue this process-local trust
    // capability, and only when its authenticator is already initialized.
    [[nodiscard]] bool HasTrustedAuthenticatedIntegrityCapability() const noexcept {
        return trusted_authenticated_integrity_capability_;
    }
};

std::shared_ptr<ConfigurationStore> CreateFileConfigurationStore(
    std::string path,
    ConfigurationSaveFaultInjector faultInjector = {},
    std::shared_ptr<ConfigurationSecretProtector> secretProtector = {},
    std::shared_ptr<ConfigurationAuthenticator> authenticator = {});
std::shared_ptr<ConfigurationStore> CreateMemoryConfigurationStore();

} // namespace GPlatform::Configuration
