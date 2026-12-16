#pragma once

#include "GPlatform/Editor/Theme.hpp"
#include "GPlatform/Editor/ThemeTokens.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>

namespace GPlatform::Editor
{
    struct ThemeProfileInfo
    {
        std::string profileId;
        std::string name;
        std::int64_t createdUnixSeconds = 0;
        std::int64_t modifiedUnixSeconds = 0;
        bool active = false;
    };

    // An owned, independent in-memory representation of every theme component
    // exposed by ThemeManager's snapshot parser.
    struct ThemeProfileSnapshot
    {
        ThemeTokenRegistry tokens;
        std::unordered_map<ThemeManager::WidgetKey, ThemeWidgetStyle> widgetStyles;
        std::unordered_map<ThemeManager::WidgetKey, WidgetStylingEngine::Entry> widgetStates;
        std::unordered_map<ThemeManager::WidgetKey, ThemeManager::WidgetKey> widgetIdentityOverrides;

        [[nodiscard]] bool IsValid() const noexcept;
        [[nodiscard]] bool Capture(const ThemeManager& manager) noexcept;
        [[nodiscard]] bool Load(const ThemeManager& manager, const std::filesystem::path& path) noexcept;
    };

    class ThemeProfile final
    {
    public:
        ThemeProfile() = default;
        ThemeProfile(ThemeProfileInfo info, std::filesystem::path filePath);

        [[nodiscard]] const ThemeProfileInfo& Info() const noexcept { return m_info; }
        [[nodiscard]] const std::filesystem::path& FilePath() const noexcept { return m_filePath; }
        [[nodiscard]] ThemeProfileSnapshot& Snapshot() noexcept { return m_snapshot; }
        [[nodiscard]] const ThemeProfileSnapshot& Snapshot() const noexcept { return m_snapshot; }
        [[nodiscard]] bool LoadSnapshot(const ThemeManager& manager) noexcept;
        [[nodiscard]] bool IsValid() const noexcept;

    private:
        ThemeProfileInfo m_info;
        std::filesystem::path m_filePath;
        ThemeProfileSnapshot m_snapshot;
    };
}
