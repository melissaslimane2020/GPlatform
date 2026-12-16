#pragma once

#include "GPlatform/Editor/ThemeProfile.hpp"
#include "GPlatform/Editor/ThemeChangeDispatcher.hpp"

#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace GPlatform::Editor
{
    class ThemeRepository final
    {
    public:
        explicit ThemeRepository(std::filesystem::path dataDirectory,
            ThemeManager& manager = ThemeManager::Instance(),
            ThemeChangeDispatcher& dispatcher = GetThemeChangeDispatcher());

        [[nodiscard]] bool InitializeRepository(const std::filesystem::path& legacyThemePath = {});
        [[nodiscard]] bool LoadRepository();
        [[nodiscard]] bool RecoverRepository();
        [[nodiscard]] bool SaveActiveProfile();

        [[nodiscard]] bool CreateProfile(std::string_view name);
        [[nodiscard]] bool DeleteProfile(std::string_view profileId);
        [[nodiscard]] bool RenameProfile(std::string_view profileId, std::string_view newName);
        [[nodiscard]] bool ActivateProfile(std::string_view profileId);
        [[nodiscard]] bool DuplicateProfile(std::string_view profileId);
        [[nodiscard]] bool ImportProfile(const std::filesystem::path& path);
        [[nodiscard]] bool ExportProfile(std::string_view profileId, const std::filesystem::path& path);

        [[nodiscard]] std::vector<ThemeProfileInfo> ListProfiles() const;
        [[nodiscard]] ThemeProfileInfo GetActiveProfile() const;
        [[nodiscard]] std::filesystem::path ActiveProfilePath() const;
        [[nodiscard]] std::string GetLastError() const;

    private:
        [[nodiscard]] bool ReadManifest();
        [[nodiscard]] bool WriteManifest();
        [[nodiscard]] bool ValidateThemeFile(const std::filesystem::path& path,
            ThemeProfileSnapshot* snapshot = nullptr) const;
        [[nodiscard]] bool ValidateName(std::string_view name, std::string* normalized = nullptr) const;
        [[nodiscard]] bool NameExists(std::string_view name, std::string_view exceptId = {}) const;
        [[nodiscard]] std::filesystem::path ProfileFile(std::string_view profileId) const;
        [[nodiscard]] ThemeProfileInfo* FindProfile(std::string_view profileId) noexcept;
        [[nodiscard]] const ThemeProfileInfo* FindProfile(std::string_view profileId) const noexcept;
        void SetError(std::string message) const;

        std::filesystem::path m_dataDirectory;
        ThemeManager* m_manager = nullptr;
        ThemeChangeDispatcher* m_dispatcher = nullptr;
        std::vector<ThemeProfileInfo> m_profiles;
        std::string m_activeProfileId;
        std::string m_defaultProfileId;
        mutable std::string m_lastError;
        mutable std::mutex m_mutex;
    };
}
