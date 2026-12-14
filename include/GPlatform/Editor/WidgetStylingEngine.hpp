#pragma once

#include "GPlatform/Editor/Theme.hpp"
#include <array>
#include <string>
#include <unordered_map>

namespace GPlatform::Editor
{
    enum class WidgetVisualState : unsigned char { Normal, Hover, Pressed, Focus, Selected, Disabled, Count };

    // A state patch only overrides explicitly supplied visual properties.
    struct WidgetStylePatch
    {
        COLORREF background = CLR_INVALID;
        COLORREF foreground = CLR_INVALID;
        COLORREF border = CLR_INVALID;
        int borderThickness = -1;
        int cornerRadius = -1;
        [[nodiscard]] bool IsEmpty() const noexcept
        {
            return background == CLR_INVALID && foreground == CLR_INVALID && border == CLR_INVALID &&
                borderThickness < 0 && cornerRadius < 0;
        }
    };

    class WidgetStylingEngine final
    {
    public:
        [[nodiscard]] bool SetStateStyle(const std::string& widgetKey, WidgetVisualState state,
            const WidgetStylePatch& patch) noexcept;
        [[nodiscard]] bool RemoveStateStyle(const std::string& widgetKey, WidgetVisualState state) noexcept;
        [[nodiscard]] bool SetState(const std::string& widgetKey, WidgetVisualState state) noexcept;
        [[nodiscard]] WidgetVisualState GetState(const std::string& widgetKey) const noexcept;
        [[nodiscard]] ThemeWidgetStyle Resolve(const std::string& widgetKey,
            const ThemeWidgetStyle& base) const noexcept;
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
