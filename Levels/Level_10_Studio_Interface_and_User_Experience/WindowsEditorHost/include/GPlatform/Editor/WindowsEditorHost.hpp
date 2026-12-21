#pragma once

#ifdef _WIN32
#include <Windows.h>

namespace GPlatform::Editor
{
    // Runs the Level 10 Windows editor host. Process/COM entry and teardown
    // remain in src/Platform/Windows/WinMain.cpp.
    int RunWindowsEditorHost(HINSTANCE instance, int showCommand);
}
#endif
