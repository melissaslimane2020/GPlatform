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
        [[nodiscard]] bool SetStateStyle(const std::string& widgetKey, WidgetVisualState state,
            const WidgetStylePatch& patch) noexcept;
        [[nodiscard]] bool RemoveStateStyle(const std::string& widgetKey, WidgetVisualState state) noexcept;
        [[nodiscard]] bool SetState(const std::string& widgetKey, WidgetVisualState state) noexcept;
        [[nodiscard]] WidgetVisualState GetState(const std::string& widgetKey) const noexcept;
        [[nodiscard]] ResolvedWidgetStyle Resolve(const std::string& widgetKey,
            const ThemeWidgetStyle& base) const;
        void RemoveWidget(const std::string& widgetKey) noexcept;
        void Clear() noexcept;

    private:
        struct Entry
        {
            std::array<WidgetStylePatch, static_cast<std::size_t>(WidgetVisualState::Count)> styles{};
            WidgetVisualState active = WidgetVisualState::Normal;
        };
        std::unordered_map<std::string, Entry> m_entries;
    };
}
