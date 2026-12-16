#pragma once

#include "GPlatform/Editor/Theme.hpp"
#include "GPlatform/Editor/ThemeTokens.hpp"

#include <filesystem>
#include <unordered_map>

namespace GPlatform::Editor
{
    class ThemeChangeDispatcher;

    // A validated, owned batch. Token registries and style maps are copied so a
    // caller may safely destroy or mutate its source data after ApplyPreview.
    struct ThemeChangeSet
    {
        bool hasTokens = false;
        ThemeTokenRegistry tokens;
        bool replaceWidgetStylesAndStates = false;
        std::unordered_map<ThemeManager::WidgetKey, ThemeWidgetStyle> widgetStyles;
        std::unordered_map<ThemeManager::WidgetKey, WidgetStylingEngine::Entry> widgetStates;

        [[nodiscard]] bool IsEmpty() const noexcept
        {
            return !hasTokens && !replaceWidgetStylesAndStates;
        }
        [[nodiscard]] bool IsValid() const noexcept
        {
            if (hasTokens && !tokens.Validate()) return false;
            if (replaceWidgetStylesAndStates)
            {
                for (const auto& item : widgetStyles)
                    if (item.first.empty()) return false;
                for (const auto& item : widgetStates)
                    if (item.first.empty()) return false;
            }
            return true;
        }
    };
}
