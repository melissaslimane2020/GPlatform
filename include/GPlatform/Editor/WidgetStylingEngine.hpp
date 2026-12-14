#pragma once

#include "GPlatform/Editor/WidgetStyleTypes.hpp"
#include <array>
#include <string>
#include <unordered_map>

namespace GPlatform::Editor
{
    class WidgetStylingEngine final
    {
    public:
        [[nodiscard]] bool SetBaseStyle(const std::string& widgetKey, const ThemeWidgetStyle& style) noexcept;
        [[nodiscard]] ThemeWidgetStyle& EditBaseStyle(const std::string& widgetKey);
        [[nodiscard]] const ThemeWidgetStyle* FindBaseStyle(const std::string& widgetKey) const noexcept;
        [[nodiscard]] const std::unordered_map<std::string, ThemeWidgetStyle>& BaseStyles() const noexcept { return m_baseStyles; }
        [[nodiscard]] bool SetStateStyle(const std::string& widgetKey, WidgetVisualState state,
            const WidgetStylePatch& patch) noexcept;
        [[nodiscard]] const WidgetStylePatch* FindStateStyle(const std::string& widgetKey, WidgetVisualState state) const noexcept;
        struct Entry
        {
            std::array<WidgetStylePatch, static_cast<std::size_t>(WidgetVisualState::Count)> styles{};
            WidgetVisualState active = WidgetVisualState::Normal;
        };
        [[nodiscard]] const std::unordered_map<std::string, Entry>& StateEntries() const noexcept { return m_entries; }
        [[nodiscard]] bool RemoveStateStyle(const std::string& widgetKey, WidgetVisualState state) noexcept;
        [[nodiscard]] bool SetState(const std::string& widgetKey, WidgetVisualState state) noexcept;
        [[nodiscard]] WidgetVisualState GetState(const std::string& widgetKey) const noexcept;
        [[nodiscard]] ResolvedWidgetStyle Resolve(const std::string& widgetKey,
            const ThemeWidgetStyle& base) const;
        [[nodiscard]] ResolvedWidgetStyle ResolveForState(const std::string& widgetKey,
            const ThemeWidgetStyle& base, WidgetVisualState state) const;
        [[nodiscard]] bool RemoveWidget(const std::string& widgetKey) noexcept;
        void Clear() noexcept;

    private:
        std::unordered_map<std::string, Entry> m_entries;
        std::unordered_map<std::string, ThemeWidgetStyle> m_baseStyles;
    };
}
