#include "GPlatform/Editor/ThemeProfile.hpp"

#include <utility>
#include <fstream>
#include <string>

namespace GPlatform::Editor
{
    bool ThemeProfileSnapshot::IsValid() const noexcept
    {
        if (!tokens.Validate()) return false;
        for (const auto& [key, style] : widgetStyles)
        {
            if (key.empty() || style.borderThickness < -1 || style.borderThickness > 8 ||
                style.cornerRadius < -1 || style.cornerRadius > 32 ||
                style.fontPoints < -1 || style.fontPoints > 72 ||
                style.fontWeight < -1 || style.fontWeight > 1000 ||
                style.width < -1 || style.width > 8192 ||
                style.height < -1 || style.height > 8192 ||
                style.fontFace.find_first_of(L"\r\n=") != std::wstring::npos)
                return false;
        }
        for (const auto& [descriptor, logicalId] : widgetIdentityOverrides)
            if (descriptor.empty() || logicalId.empty()) return false;
        for (const auto& [key, entry] : widgetStates)
        {
            if (key.empty() || static_cast<std::size_t>(entry.active) >=
                static_cast<std::size_t>(WidgetVisualState::Count))
                return false;
            for (const auto& patch : entry.styles)
                if (patch.borderThickness < -1 || patch.borderThickness > 8 ||
                    patch.cornerRadius < -1 || patch.cornerRadius > 32)
                    return false;
        }
        return true;
    }

    bool ThemeProfileSnapshot::Capture(const ThemeManager& manager) noexcept
    {
        try
        {
            ThemeProfileSnapshot candidate;
            if (!manager.ExportTokens(candidate.tokens) || !candidate.tokens.Validate())
                return false;
            candidate.widgetStyles = manager.WidgetStyles();
            candidate.widgetStates = manager.WidgetStateEntries();
            candidate.widgetIdentityOverrides = manager.WidgetIdentityOverrides();
            if (!candidate.IsValid()) return false;
            *this = std::move(candidate);
            return true;
        }
        catch (...) { return false; }
    }

    bool ThemeProfileSnapshot::Load(const ThemeManager& manager,
        const std::filesystem::path& path) noexcept
    {
        try
        {
            if (path.empty()) return false;
            std::ifstream input(path, std::ios::binary);
            if (!input) return false;
            bool supportedVersion = false;
            std::string line;
            while (std::getline(input, line))
            {
                if (!line.empty() && line.back() == '\\r') line.pop_back();
                if (line.rfind("theme_version=", 0) == 0)
                {
                    const auto version = line.substr(std::string("theme_version=").size());
                    supportedVersion = version == "3" || version == "4";
                    break;
                }
            }
            if (input.bad() || !supportedVersion) return false;

            ThemeProfileSnapshot candidate;
            if (!manager.LoadSnapshot(path, candidate.tokens,
                candidate.widgetStyles, candidate.widgetStates,
                &candidate.widgetIdentityOverrides) || !candidate.IsValid())
                return false;
            *this = std::move(candidate);
            return true;
        }
        catch (...) { return false; }
    }

    ThemeProfile::ThemeProfile(ThemeProfileInfo info, std::filesystem::path filePath)
        : m_info(std::move(info)), m_filePath(std::move(filePath))
    {
    }

    bool ThemeProfile::LoadSnapshot(const ThemeManager& manager) noexcept
    {
        return m_snapshot.Load(manager, m_filePath);
    }

    bool ThemeProfile::IsValid() const noexcept
    {
        return !m_info.profileId.empty() && !m_info.name.empty() &&
            !m_filePath.empty() && m_snapshot.IsValid();
    }
}
