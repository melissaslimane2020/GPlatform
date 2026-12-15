#pragma once
#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Core/Memory.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Scene/SceneDependencyGraph.hpp"
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace GPlatform::Scene
{
    enum class SceneLifecycleState : std::uint8_t
    {
        Empty, Creating, Loading, Active, Saving, Closing, Failed
    };

    struct SceneLifecycleChangedEvent
    {
        SceneLifecycleState previous = SceneLifecycleState::Empty;
        SceneLifecycleState current = SceneLifecycleState::Empty;
        std::uint64_t generation = 0;
        std::string sceneId;
        std::string reason;
    };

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
        [[nodiscard]] bool ReloadCurrentScene();
        [[nodiscard]] bool RestoreCurrentSceneFrom(const std::filesystem::path& snapshotPath);
        [[nodiscard]] bool ReplaceCurrentScene(Scene&& candidate);
        // Atomically activates a fully parsed/validated candidate. Unlike
        // ReplaceCurrentScene this also supports an initially empty manager.
        [[nodiscard]] bool ActivateLoadedScene(Scene&& candidate,
            const std::filesystem::path& path);
        [[nodiscard]] const std::filesystem::path& GetCurrentPath() const noexcept { return m_currentPath; }
        [[nodiscard]] SceneLifecycleState GetLifecycleState() const noexcept { return m_state; }
        [[nodiscard]] std::uint64_t GetGeneration() const noexcept { return m_generation; }
        [[nodiscard]] const std::string& LastError() const noexcept { return m_lastError; }
        [[nodiscard]] bool HasUnsavedChanges() const noexcept { return m_current && m_current->dirty; }

        [[nodiscard]] bool RegisterDependencyScene(const std::string& sceneId,
            std::string* error = nullptr)
        { return m_dependencyGraph.RegisterScene(sceneId, error); }
        [[nodiscard]] bool UnregisterDependencyScene(const std::string& sceneId,
            std::string* error = nullptr)
        { return m_dependencyGraph.UnregisterScene(sceneId, error); }
        [[nodiscard]] bool AddSceneDependency(const std::string& sceneId,
            const std::string& dependencyId, std::string* error = nullptr)
        { return m_dependencyGraph.AddDependency(sceneId, dependencyId, error); }
        [[nodiscard]] bool RemoveSceneDependency(const std::string& sceneId,
            const std::string& dependencyId, std::string* error = nullptr)
        { return m_dependencyGraph.RemoveDependency(sceneId, dependencyId, error); }
        [[nodiscard]] bool BuildSceneLoadOrder(const std::string& sceneId,
            std::vector<std::string>& order, std::string* error = nullptr) const
        { return m_dependencyGraph.BuildLoadOrder(sceneId, order, error); }
        [[nodiscard]] bool BuildSceneUnloadOrder(const std::string& sceneId,
            std::vector<std::string>& order, std::string* error = nullptr) const
        { return m_dependencyGraph.BuildUnloadOrder(sceneId, order, error); }
        [[nodiscard]] const SceneDependencyGraph& GetDependencyGraph() const noexcept
        { return m_dependencyGraph; }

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
        void PublishActivated() noexcept;
        void PublishClosed() noexcept;
        void Transition(SceneLifecycleState next, const char* reason) noexcept;
        void RecordFailure(const char* reason, SceneLifecycleState restoreState) noexcept;
        Core::PoolAllocator m_scenePool{sizeof(Scene), 2};
        ScenePtr m_current{nullptr, SceneDeleter{&m_scenePool}};
        SceneDependencyGraph m_dependencyGraph;
        std::filesystem::path m_currentPath;
        Core::EventBus* m_events = nullptr;
        SceneLifecycleState m_state = SceneLifecycleState::Empty;
        std::uint64_t m_generation = 0;
        std::string m_lastError;
    };
}
