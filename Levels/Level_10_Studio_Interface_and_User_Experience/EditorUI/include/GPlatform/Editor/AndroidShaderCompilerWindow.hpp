#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <filesystem>

namespace GPlatform::Editor
{
    // Modeless Level 10 UI for the Level 2 Vulkan/GLES shader cooking pipelines.
    // Reports host preparation separately from target-device runtime readiness.
    void ShowAndroidShaderCompilerWindow(HWND owner, const std::filesystem::path& gplatformRoot,
        const std::filesystem::path& pythonExecutable);
}
