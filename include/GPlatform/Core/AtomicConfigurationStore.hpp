#pragma once

#include "GPlatform/Core/Configuration.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace GPlatform::Core
{
    enum class AtomicConfigurationLoadSource
    {
        Primary,
        Backup,
        NotFound,
        Failed
    };

    struct AtomicConfigurationReport
    {
        AtomicConfigurationLoadSource source = AtomicConfigurationLoadSource::Failed;
        std::filesystem::path primaryPath;
        std::filesystem::path backupPath;
        bool backupCreated = false;
        bool primaryRestored = false;
        std::string message;
    };

    // Crash-resilient persistence for Configuration. Save writes and flushes a
    // sibling temporary file before atomically replacing the primary file.
    // A verified previous generation is retained as ".bak".
    class AtomicConfigurationStore final
    {
    public:
        [[nodiscard]] bool Save(const Configuration& configuration,
            const std::filesystem::path& path,
            AtomicConfigurationReport* report = nullptr,
            std::vector<ConfigurationValidationIssue>* issues = nullptr) const;

        // Loads the primary file, falling back to a checksum-verified backup.
        // A recovered backup is also copied back to the primary path atomically.
        [[nodiscard]] bool Load(Configuration& configuration,
            const std::filesystem::path& path,
            AtomicConfigurationReport* report = nullptr,
            std::vector<ConfigurationValidationIssue>* issues = nullptr) const;

        [[nodiscard]] bool RestoreBackup(const std::filesystem::path& path,
            AtomicConfigurationReport* report = nullptr) const;

        [[nodiscard]] static std::filesystem::path BackupPath(const std::filesystem::path& path);
    };
}
