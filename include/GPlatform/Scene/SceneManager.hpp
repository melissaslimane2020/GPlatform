#pragma once
#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Core/Memory.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include <filesystem>
#include <memory>

namespace GPlatform::Scene
{
    struct SceneActivatedEvent
    {
        std::string id;
        std::wstring name;
        std::filesystem::path path;
    };
    struct SceneSavedEvent { std::string id; std::filesystem::path path; };
    struct SceneClosedEvent { std::string id; std::wstring name; };

    class SceneManager final
    {
    public:
        SceneManager();
        void SetEventBus(Core::EventBus* events) noexcept;
        [[nodiscard]] Scene& NewScene(std::wstring name = L"Untitled Scene");
        [[nodiscard]] bool OpenScene(const std::filesystem::path& path);
        [[nodiscard]] bool SaveCurrentScene();
        [[nodiscard]] bool SaveCurrentSceneAs(const std::filesystem::path& path);
        [[nodiscard]] bool RestoreCurrentSceneFrom(const std::filesystem::path& snapshotPath);
        [[nodiscard]] bool ReplaceCurrentScene(Scene&& candidate);
        [[nodiscard]] const std::filesystem::path& GetCurrentPath() const noexcept { return m_currentPath; }
        void Close() noexcept;
        [[nodiscard]] Scene* GetCurrentScene() noexcept { return m_current.get(); }
        [[nodiscard]] const Scene* GetCurrentScene() const noexcept { return m_current.get(); }
    private:
        struct SceneDeleter
        {
            Core::PoolAllocator* allocator = nullptr;
            void operator()(Scene* scene) const noexcept
            {
                if (!scene) return;
                scene->~Scene();
                allocator->Deallocate(scene);
            }
        };
        using ScenePtr = std::unique_ptr<Scene, SceneDeleter>;

        void BindCurrentScene() noexcept;
        void PublishActivated();
        Core::PoolAllocator m_scenePool{sizeof(Scene), 2};
        ScenePtr m_current{nullptr, SceneDeleter{&m_scenePool}};
        std::filesystem::path m_currentPath;
        Core::EventBus* m_events = nullptr;
    };
}
