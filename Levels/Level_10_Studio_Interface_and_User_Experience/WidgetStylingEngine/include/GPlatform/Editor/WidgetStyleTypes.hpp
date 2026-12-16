#pragma once

#include <Windows.h>
#include <string>

namespace GPlatform::Editor
{
    // Per-widget base style. CLR_INVALID/-1 means inherit the shared theme token.
    struct ThemeWidgetStyle
    {
        COLORREF background = CLR_INVALID;
        COLORREF foreground = CLR_INVALID;
        COLORREF border = CLR_INVALID;
        COLORREF hover = CLR_INVALID;
        COLORREF pressed = CLR_INVALID;
        int borderThickness = -1;
        int cornerRadius = -1;
        int fontPoints = -1;
        int fontWeight = -1;
        int width = -1;
        int height = -1;
        std::wstring fontFace;
        bool enabled = true;
        bool visible = true;
    };

    struct ResolvedWidgetStyle
    {
        COLORREF background = CLR_INVALID;
        COLORREF foreground = CLR_INVALID;
        COLORREF border = CLR_INVALID;
        COLORREF hover = CLR_INVALID;
        COLORREF pressed = CLR_INVALID;
        int borderThickness = -1;
        int cornerRadius = -1;
    };

    enum class WidgetVisualState : unsigned char
    {
        Normal, Hover, Pressed, Focus, Selected, Disabled,
        Checked, Expanded, Collapsed, Error, Warning, Loading, Count
    };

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
}
