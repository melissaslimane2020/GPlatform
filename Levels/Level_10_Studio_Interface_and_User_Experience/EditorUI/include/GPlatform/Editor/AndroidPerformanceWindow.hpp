#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <filesystem>

namespace GPlatform::Editor
{
    // Opens the modeless Level 10 Android device, deployment and APA workflow.
    // Level 2 remains the owner of all device/build/session semantics.
    void ShowAndroidPerformanceWindow(HWND owner, const std::filesystem::path& gplatformRoot,
        const std::filesystem::path& pythonExecutable);
}
