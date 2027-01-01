#include "GPlatform/Editor/WindowsEditorHost.hpp"

#include <objbase.h>
#include <cstdlib>

// The Windows subsystem target is Unicode. Keep the process entry point thin:
// initialize COM, delegate to the Level 10 host, and release COM on return.
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand)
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
