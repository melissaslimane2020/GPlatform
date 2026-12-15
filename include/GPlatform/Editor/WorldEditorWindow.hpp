#pragma once
#include <Windows.h>
#include <functional>

namespace GPlatform::Scene { class SceneManager; }

namespace GPlatform::Editor
{
    // Opens the editor-owned multi-world workspace. All commands mutate the
    // selected MultiWorldManager world directly; snapshots use the runtime serializer.
    [[nodiscard]] bool ShowWorldEditorWindow(HWND owner, HINSTANCE instance,
        Scene::SceneManager* scenes, std::function<void()> onSceneApplied = {});
    void CloseWorldEditorWindow() noexcept;
}
