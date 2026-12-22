#pragma once
#include <Windows.h>

namespace GPlatform::Editor
{
    [[nodiscard]] bool ShowLogViewerWindow(HWND owner, HINSTANCE instance);
    void CloseLogViewerWindow() noexcept;
}
