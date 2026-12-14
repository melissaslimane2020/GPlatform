#pragma once

#include <Windows.h>
#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif
#include <filesystem>

namespace GPlatform::Editor
{
    inline constexpr UINT ThemeDesignerThemeChangedMessage = WM_APP + 0x4A;

    class ThemeDesigner final
    {
    public:
        // Opens the model-backed native Theme Designer workspace.
        // Returns true only when the user successfully saves the edited theme.
        [[nodiscard]] static bool Show(HWND owner, const std::filesystem::path& themePath) noexcept;
        // Scales direct child HWND geometry between DPI coordinate spaces; exposed for deterministic Windows tests.
        [[nodiscard]] static bool ScaleChildWindowsForDpi(HWND parent, UINT oldDpi, UINT newDpi) noexcept;
    };
}
