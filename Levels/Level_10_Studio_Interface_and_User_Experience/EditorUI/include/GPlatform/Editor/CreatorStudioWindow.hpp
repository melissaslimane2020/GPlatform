#pragma once
#include <Windows.h>
#include <filesystem>
#include <functional>
namespace GPlatform::Editor
{
    [[nodiscard]] bool ShowCreatorStudioWindow(HWND owner, HINSTANCE instance,
        std::function<void(const std::filesystem::path&)> onRecordingValidated = {});
    void CloseCreatorStudioWindow() noexcept;
}
