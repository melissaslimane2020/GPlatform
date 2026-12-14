#pragma once

#include <Windows.h>

namespace GPlatform::Editor
{
    class ThemeRepository;
    [[nodiscard]] bool ShowThemeProfilesDialog(HWND owner, ThemeRepository& repository) noexcept;
}
