#pragma once
#include <Windows.h>

namespace GPlatform::Editor
{
    // Opens the editor-owned multi-world workspace. All commands mutate the
    // selected MultiWorldManager world directly; snapshots use the runtime serializer.
    [[nodiscard]] bool ShowWorldEditorWindow(HWND owner, HINSTANCE instance);
    void CloseWorldEditorWindow() noexcept;
}
