#pragma once

#include "GPlatform/Project/AssetRegistry.hpp"
#include "GPlatform/Runtime/Internal/GameRuntime.hpp"
#include "GPlatform/Scene/World.hpp"
#include <functional>

#include <Windows.h>
#include <filesystem>

namespace GPlatform::Editor
{
    // A lightweight editor tool window that reuses the project's AssetRegistry
    // and the single GameRuntime AudioEngine. It deliberately exposes only
    // controls supported by the current AudioVoice API.
    [[nodiscard]] bool ShowAudioEditorWindow(HWND owner, HINSTANCE instance,
        Runtime::GameRuntime& runtime, Project::AssetRegistry& assets,
        const std::filesystem::path& projectRoot);
    void SetAudioEditorSelection(const Scene::World* world, Scene::EntityId entity,
        const std::string& sourceId, std::function<void(Scene::EntityId, const std::string&)> onSelectionChanged);
    void StopAudioEditorPreview() noexcept;
    void CloseAudioEditorWindow() noexcept;
}
