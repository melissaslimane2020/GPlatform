#pragma once
#include <Windows.h>
namespace GPlatform::Editor
{
    [[nodiscard]] bool ShowCreatorStudioWindow(HWND owner, HINSTANCE instance);
    void CloseCreatorStudioWindow() noexcept;
}
