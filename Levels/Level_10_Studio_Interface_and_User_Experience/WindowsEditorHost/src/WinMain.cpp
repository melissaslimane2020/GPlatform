#include "GPlatform/Editor/WindowsEditorHost.hpp"

#include <objbase.h>
#include <cstdlib>

// The Windows subsystem target is linked with the ANSI WinMain CRT entry
// point. The host itself uses wide Win32 APIs, so no command-line conversion
// is needed here.
int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int showCommand)
{
    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(comResult))
        return EXIT_FAILURE;

    int result = EXIT_FAILURE;
    try
    {
        result = GPlatform::Editor::RunWindowsEditorHost(instance, showCommand);
    }
    catch (...)
    {
        MessageBoxW(nullptr, L"GPlatform could not start the Windows editor host.",
            L"GPlatform", MB_OK | MB_ICONERROR);
    }

    CoUninitialize();
    return result;
}
