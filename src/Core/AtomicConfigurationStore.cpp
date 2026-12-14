#include "GPlatform/Core/AtomicConfigurationStore.hpp"
#include "GPlatform/Core/ConfigurationSecurity.hpp"

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <iterator>
#include <mutex>
#include <utility>

#include <cstdint>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <system_error>

namespace GPlatform::Core
{
    namespace
    {
        // Serialize the complete read/backup/replace transaction within this process.
        // This prevents concurrent Configuration instances from racing on the same .cfg/.bak pair.
        std::mutex g_configurationPersistenceMutex;

        constexpr char HeaderPrefix[] = "# GPLATFORM_ATOMIC_V1 checksum=";

        std::uint64_t Hash(std::string_view bytes)
        {
            std::uint64_t value = 14695981039346656037ull;
            for (const char character : bytes)
            {
                value ^= static_cast<unsigned char>(character);
                value *= 1099511628211ull;
            }
            return value;
        }

        std::string HexHash(std::string_view bytes)
        {
            std::ostringstream stream;
            stream << std::hex << std::setfill('0') << std::setw(16) << Hash(bytes);
            return stream.str();
        }

        bool DecodeAndVerify(const std::filesystem::path& path, std::string& bytes)
        {
            std::ifstream input(path, std::ios::binary);
            if (!input) return false;
            bytes.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
            if (input.bad()) return false;

            const auto newline = bytes.find('\n');
            if (newline == std::string::npos) return false;
            const std::string_view firstLine(bytes.data(), newline);
            if (firstLine.rfind(HeaderPrefix, 0) != 0) return false;
            const auto expected = firstLine.substr(sizeof(HeaderPrefix) - 1);
            const std::string_view payload(bytes.data() + newline + 1, bytes.size() - newline - 1);
            if (expected.size() != 16 || expected != HexHash(payload)) return false;
            return true;
        }

        std::filesystem::path TemporaryPath(const std::filesystem::path& target)
        {
            static std::atomic_uint64_t sequence{0};
            const auto suffix = L".tmp." + std::to_wstring(GetCurrentProcessId()) +
                L"." + std::to_wstring(GetTickCount64()) +
                L"." + std::to_wstring(sequence.fetch_add(1, std::memory_order_relaxed));
            return std::filesystem::path(target.native() + suffix);
        }

        bool WriteDurable(const std::filesystem::path& path, std::string_view bytes)
        {
            HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE) return false;

            std::size_t offset = 0;
            bool ok = true;
            while (offset < bytes.size())
            {
                const DWORD chunk = static_cast<DWORD>(
                    (bytes.size() - offset) > 1024u * 1024u ? 1024u * 1024u : bytes.size() - offset);
                DWORD written = 0;
                if (!WriteFile(file, bytes.data() + offset, chunk, &written, nullptr) ||
                    written == 0)
                {
                    ok = false;
                    break;
                }
                offset += written;
            }
            if (ok) ok = FlushFileBuffers(file) != FALSE;
            CloseHandle(file);
            if (!ok) DeleteFileW(path.c_str());
            return ok;
        }

        bool AtomicReplace(const std::filesystem::path& temporary,
            const std::filesystem::path& target)
        {
            // The temporary file is created beside the destination, so this is
            // a same-volume rename with replace-existing and write-through semantics.
            return MoveFileExW(temporary.c_str(), target.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
        }

        void AddIssue(std::vector<ConfigurationValidationIssue>* issues,
            const std::filesystem::path& path, std::string code, std::string message)
        {
            if (issues)
            {
                issues->clear();
                issues->push_back({path.string(), std::move(message), {}, std::move(code)});
            }
        }

        bool WriteVerifiedSnapshot(const std::filesystem::path& target,
            std::string_view payload)
        {
            const std::string bytes = std::string(HeaderPrefix) + HexHash(payload) + "\n" +
                std::string(payload);
            const auto temporary = TemporaryPath(target);
            if (!WriteDurable(temporary, bytes)) return false;
            if (!AtomicReplace(temporary, target))
            {
                DeleteFileW(temporary.c_str());
                return false;
            }
            return true;
        }
    }

    std::filesystem::path AtomicConfigurationStore::BackupPath(const std::filesystem::path& path)
    {
        return std::filesystem::path(path.native() + L".bak");
    }

    bool AtomicConfigurationStore::Save(const Configuration& configuration,
        const std::filesystem::path& path, AtomicConfigurationReport* report,
        std::vector<ConfigurationValidationIssue>* issues) const
    {
        const std::lock_guard<std::mutex> persistenceLock(g_configurationPersistenceMutex);
        if (report)
        {
            *report = {};
            report->primaryPath = path;
            report->backupPath = BackupPath(path);
        }
        if (issues) issues->clear();

        if (configuration.m_schema)
        {
            std::vector<ConfigurationValidationIssue> validation;
            if (!configuration.m_schema->Validate(configuration.m_values, validation))
            {
                if (issues) *issues = std::move(validation);
                if (report) report->message = "Configuration validation failed; no file was changed.";
                return false;
            }
        }

        std::error_code filesystemError;
        const auto parent = path.parent_path();
        if (!parent.empty())
        {
            std::filesystem::create_directories(parent, filesystemError);
            if (filesystemError)
            {
                AddIssue(issues, path, "io.directory_failed", "Could not create the configuration directory.");
                return false;
            }
        }

        // Deterministic ordering makes snapshots and checksums stable across runs.
        std::vector<std::pair<std::string, std::string>> entries(
            configuration.m_values.begin(), configuration.m_values.end());
        std::sort(entries.begin(), entries.end(), [](const auto& left, const auto& right) {
            return left.first < right.first;
        });
        std::string payload;
        for (auto& [key, value] : entries)
        {
            if (ConfigurationSecurity::IsSensitiveKey(key) && !value.starts_with("dpapi:v1:"))
            {
                std::string protectedValue;
                if (!ConfigurationSecurity::ProtectSecret(value, protectedValue))
                {
                    AddIssue(issues, path, "security.secret_encryption_failed",
                        "A sensitive configuration value could not be encrypted; no snapshot was written.");
                    if (report) report->message = "Sensitive value encryption failed; configuration was not saved.";
                    return false;
                }
                value = std::move(protectedValue);
            }
            payload += key + " = " + value + "\n";
        }

        const auto backup = BackupPath(path);
        const bool primaryExists = GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
        if (primaryExists)
        {
            std::string oldBytes;
            const bool checksumValid = DecodeAndVerify(path, oldBytes);
            const auto newline = oldBytes.find('\n');
            const std::string_view firstLine(oldBytes.data(),
                newline == std::string::npos ? oldBytes.size() : newline);
            const bool hasAtomicHeader = firstLine.rfind(HeaderPrefix, 0) == 0;

            // Never promote a damaged atomic generation into the backup. Legacy
            // pre-checksum .cfg files are parsed and schema-validated before backup.
            if (checksumValid || !hasAtomicHeader)
            {
                Configuration previous;
                previous.m_schema = configuration.m_schema;
                const bool defaultsReady = !previous.m_schema || previous.ApplyDefaults();
                if (defaultsReady && previous.LoadDirect(path, nullptr))
                {
                    std::vector<std::pair<std::string, std::string>> previousEntries(
                        previous.m_values.begin(), previous.m_values.end());
                    std::sort(previousEntries.begin(), previousEntries.end(),
                        [](const auto& left, const auto& right) { return left.first < right.first; });
                    std::string previousPayload;
                    for (const auto& [key, storedValue] : previousEntries)
                    {
                        std::string value = storedValue;
                        if (ConfigurationSecurity::IsSensitiveKey(key) && !value.starts_with("dpapi:v1:"))
                        {
                            std::string protectedValue;
                            if (!ConfigurationSecurity::ProtectSecret(value, protectedValue))
                            {
                                AddIssue(issues, path, "security.backup_encryption_failed",
                                    "A sensitive value could not be encrypted for the configuration backup.");
                                if (report) report->message = "Sensitive backup encryption failed; save was aborted.";
                                return false;
                            }
                            value = std::move(protectedValue);
                        }
                        previousPayload += key + " = " + value + "\n";
                    }

                    if (!WriteVerifiedSnapshot(backup, previousPayload) ||
                        !ConfigurationSecurity::ApplyPrivateFilePermissions(backup))
                    {
                        AddIssue(issues, path, "io.backup_failed",
                            "The previous valid configuration could not be backed up; save was aborted.");
                        if (report) report->message = "Backup creation failed; primary file was preserved.";
                        return false;
                    }
                    if (report) report->backupCreated = true;
                }
            }
        }

        if (!WriteVerifiedSnapshot(path, payload) ||
            !ConfigurationSecurity::ApplyPrivateFilePermissions(path))
        {
            AddIssue(issues, path, "io.atomic_replace_failed",
                "The durable temporary file could not atomically replace the configuration or secure its permissions.");
            if (report) report->message = "Atomic replacement or private permission enforcement failed; the verified backup remains available.";
            return false;
        }
        if (report) report->message = "Configuration snapshot committed atomically with private file permissions.";
        return true;
    }

    bool AtomicConfigurationStore::Load(Configuration& configuration,
        const std::filesystem::path& path, AtomicConfigurationReport* report,
        std::vector<ConfigurationValidationIssue>* issues) const
    {
        const std::lock_guard<std::mutex> persistenceLock(g_configurationPersistenceMutex);
        if (report)
        {
            *report = {};
            report->primaryPath = path;
            report->backupPath = BackupPath(path);
        }
        if (issues) issues->clear();

        bool loadedLegacyPrimary = false;
        const auto tryLoad = [&](const std::filesystem::path& candidatePath,
            Configuration& destination) -> bool
        {
            std::string bytes;
            const bool checksumValid = DecodeAndVerify(candidatePath, bytes);
            if (!checksumValid)
            {
                // Existing GPlatform releases wrote plain .cfg files. Continue to
                // accept those files, but never treat a damaged atomic envelope as legacy.
                if (candidatePath != path) return false;
                const auto newline = bytes.find('\n');
                const std::string_view firstLine(bytes.data(),
                    newline == std::string::npos ? bytes.size() : newline);
                if (firstLine.rfind(HeaderPrefix, 0) == 0) return false;

                Configuration candidate = destination;
                if (!candidate.LoadDirect(candidatePath, issues)) return false;
                destination = std::move(candidate);
                loadedLegacyPrimary = true;
                return true;
            }

            Configuration candidate = destination;
            if (!candidate.LoadDirect(candidatePath, issues)) return false;
            destination = std::move(candidate);
            return true;
        };

        if (tryLoad(path, configuration))
        {
            if (report)
            {
                report->source = AtomicConfigurationLoadSource::Primary;
                report->message = loadedLegacyPrimary
                    ? "Legacy configuration loaded without modifying the source; its next save will create a verified backup and atomic snapshot."
                    : "Primary configuration passed checksum and schema validation.";
            }
            return true;
        }

        const auto backup = BackupPath(path);
        if (tryLoad(backup, configuration))
        {
            std::string backupBytes;
            const bool readBackup = DecodeAndVerify(backup, backupBytes);
            const bool restored = readBackup && WriteVerifiedSnapshot(path,
                std::string_view(backupBytes).substr(backupBytes.find('\n') + 1)) &&
                ConfigurationSecurity::ApplyPrivateFilePermissions(path);
            if (report)
            {
                report->source = AtomicConfigurationLoadSource::Backup;
                report->primaryRestored = restored;
                report->message = restored
                    ? "Primary was invalid; verified backup was loaded and restored."
                    : "Primary was invalid; verified backup was loaded, but primary repair failed.";
            }
            if (!restored)
                AddIssue(issues, path, "recovery.primary_restore_failed",
                    "Backup was loaded successfully, but the primary file could not be restored.");
            return true;
        }

        std::error_code primaryError;
        std::error_code backupError;
        const bool primaryExists = std::filesystem::exists(path, primaryError);
        const bool backupExists = std::filesystem::exists(backup, backupError);
        if (!primaryExists && !backupExists && !primaryError && !backupError)
        {
            if (report)
            {
                report->source = AtomicConfigurationLoadSource::NotFound;
                report->message = "No persisted configuration or backup exists.";
            }
            AddIssue(issues, path, "io.not_found", "Configuration and backup files do not exist.");
            return false;
        }

        if (report)
        {
            report->source = AtomicConfigurationLoadSource::Failed;
            report->message = "Neither primary nor backup passed integrity and schema validation.";
        }
        AddIssue(issues, path, "recovery.no_valid_generation",
            "Configuration and backup are both corrupt or invalid for the active schema.");
        return false;
    }

    bool AtomicConfigurationStore::RestoreBackup(const std::filesystem::path& path,
        AtomicConfigurationReport* report) const
    {
        const std::lock_guard<std::mutex> persistenceLock(g_configurationPersistenceMutex);
        if (report)
        {
            *report = {};
            report->primaryPath = path;
            report->backupPath = BackupPath(path);
        }
        std::string backupBytes;
        if (!DecodeAndVerify(BackupPath(path), backupBytes))
        {
            if (report) report->message = "No checksum-valid backup is available.";
            return false;
        }
        const auto payload = std::string_view(backupBytes).substr(backupBytes.find('\n') + 1);
        const bool restored = WriteVerifiedSnapshot(path, payload) &&
            ConfigurationSecurity::ApplyPrivateFilePermissions(path);
        if (report)
        {
            report->primaryRestored = restored;
            report->source = restored ? AtomicConfigurationLoadSource::Backup :
                AtomicConfigurationLoadSource::Failed;
            report->message = restored ? "Backup restored atomically." :
                "Backup was valid but atomic restoration failed.";
        }
        return restored;
    }
}
