#pragma once
#include "ConfigurationSnapshot.hpp"
#include "ConfigurationStore.hpp"
#include "ConfigurationResult.hpp"
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace GPlatform::Configuration {

class ConfigurationBackupRepository final {
public:
    struct BackupInfo {
        std::string id;
        std::uint64_t revision{0};
        std::uint64_t created_unix_ms{0};
    };
    struct RestoreChange {
        std::string key;
        bool before_exists{false};
        bool after_exists{false};
        ConfigurationValue before;
        ConfigurationValue after;
        bool redacted{false};
    };
    struct RestorePreview {
        std::string preview_id;
        std::string backup_id;
        std::uint64_t base_revision{0};
        std::vector<RestoreChange> changes;
    };

    ConfigurationBackupRepository(std::string directory,std::size_t retention_count = 20,
        std::shared_ptr<ConfigurationSecretProtector> secret_protector = {},
        std::shared_ptr<ConfigurationAuthenticator> authenticator = {});
    ~ConfigurationBackupRepository();
    ConfigurationResult<BackupInfo> CreateSnapshot(const ConfigurationSnapshot& snapshot);
    [[nodiscard]] bool SupportsAuthenticatedIntegrity() const noexcept;
    ConfigurationResult<std::vector<BackupInfo>> ListSnapshots() const;
    ConfigurationResult<RestorePreview> PreviewRestore(const std::string& backup_id,
        const ConfigurationSnapshot& current,const std::vector<std::string>& selected_keys = {});
    ConfigurationResult<ConfigurationSnapshot> CommitRestore(const std::string& preview_id,
        const ConfigurationSnapshot& current);
    ConfigurationResult<void> ApplyRetention();
private:
    struct PendingRestore {
        RestorePreview preview;
        ConfigurationSnapshot target;
        std::vector<std::string> selected_keys;
    };
    std::string directory_;
    std::size_t retention_count_;
    std::shared_ptr<ConfigurationSecretProtector> secret_protector_;
    std::shared_ptr<ConfigurationAuthenticator> authenticator_;
    mutable std::mutex mutex_;
    std::map<std::string,PendingRestore,std::less<>> pending_;
    std::uint64_t next_preview_id_{1};
    std::string PathFor(const std::string& id) const;
};

} // namespace GPlatform::Configuration
