#pragma once

#include <Windows.h>
#include <filesystem>

namespace GPlatform::Editor
{
    class ThemeDesigner final
    {
    public:
        // Opens the model-backed native Theme Designer workspace.
        // Returns true only when the user successfully saves the edited theme.
        [[nodiscard]] static bool Show(HWND owner, const std::filesystem::path& themePath) noexcept;
    };
}
