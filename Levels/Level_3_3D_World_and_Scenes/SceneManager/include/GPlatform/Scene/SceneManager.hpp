#pragma once
#include "GPlatform/Core/EventBus.hpp"
#include "Engine/Memory/Allocator.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Scene/SceneReferenceManager.hpp"
#include "GPlatform/Scene/SceneDependencyGraph.hpp"
#include "GPlatform/Scene/SceneInstancingSystem.hpp"
#include "GPlatform/Scene/SceneProfiler.hpp"
#include "GPlatform/Scene/SystemScheduler.hpp"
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

        // The editor mutates a private scene copy until commit is explicitly requested.
        [[nodiscard]] bool BeginEditorSandbox(std::string* error = nullptr);
        [[nodiscard]] Scene* GetEditorSandbox() noexcept;
        [[nodiscard]] const Scene* GetEditorSandbox() const noexcept;
        [[nodiscard]] bool HasEditorSandbox() const noexcept { return !m_editorSandboxId.empty(); }
        [[nodiscard]] bool CommitEditorSandbox(std::string* error = nullptr);
        [[nodiscard]] bool DiscardEditorSandbox() noexcept;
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

        [[nodiscard]] SceneReferenceManager& GetSceneReferenceManager() noexcept
        { return m_references; }
        [[nodiscard]] const SceneReferenceManager& GetSceneReferenceManager() const noexcept
        { return m_references; }

        // Scene templates and instances are managed independently from the single
        // active editing scene, so multiple instances can coexist without scene swaps.
        [[nodiscard]] bool RegisterSceneTemplate(const std::string& templateId,
            const Scene& source, std::string* error = nullptr)
        { return m_instancing.RegisterTemplate(templateId, source, error); }
        [[nodiscard]] bool ReplaceSceneTemplate(const std::string& templateId,
            const Scene& source, std::string* error = nullptr)
        { return m_instancing.ReplaceTemplate(templateId, source, error); }
        [[nodiscard]] bool UnregisterSceneTemplate(const std::string& templateId) noexcept
        { return m_instancing.UnregisterTemplate(templateId); }
        [[nodiscard]] bool InstantiateSceneTemplate(const std::string& templateId,
            std::string& instanceId, std::string* error = nullptr)
        { return m_instancing.InstantiateTemplate(templateId, instanceId, error); }
        [[nodiscard]] bool InstantiateSceneCopy(const Scene& source,
            std::string& instanceId, std::string* error = nullptr)
        { return m_instancing.Instantiate(source, instanceId, error); }
        [[nodiscard]] Scene* GetSceneInstance(const std::string& instanceId) noexcept
        { return m_instancing.GetInstance(instanceId); }
        [[nodiscard]] const Scene* GetSceneInstance(const std::string& instanceId) const noexcept
        { return m_instancing.GetInstance(instanceId); }
        [[nodiscard]] bool DestroySceneInstance(const std::string& instanceId)
        {
            if (!m_instancing.GetInstance(instanceId)) return false;
            (void)m_references.RemoveAllForScene(instanceId);
            if (!m_instancing.DestroyInstance(instanceId)) return false;
            m_profiler->ForgetScene(instanceId);
            return true;
        }
        [[nodiscard]] SceneInstancingSystem& GetSceneInstancingSystem() noexcept
        { return m_instancing; }
        [[nodiscard]] const SceneInstancingSystem& GetSceneInstancingSystem() const noexcept
        { return m_instancing; }

        // Runtime entry points: the game loop reports measured frame and phase
        // durations against the exact active or instantiated scene identity.
        void RecordSceneFrame(const Scene& scene, double frameMilliseconds)
        { m_profiler->RecordFrame(scene, frameMilliseconds); }
        void RecordScenePhase(const std::string& sceneId, const std::string& phase,
            double milliseconds)
        { m_profiler->RecordPhase(sceneId, phase, milliseconds); }
        void AttachSceneScheduler(const std::string& sceneId, SystemScheduler& scheduler)
        {
            const std::weak_ptr<SceneProfiler> profiler = m_profiler;
            scheduler.SetExecutionObserver([profiler, sceneId](const std::string& system,
                double milliseconds, bool, const std::string&) {
                if (const auto active = profiler.lock())
                    active->RecordPhase(sceneId, system, milliseconds);
            });
        }
        [[nodiscard]] SceneProfiler& GetSceneProfiler() noexcept { return *m_profiler; }
        [[nodiscard]] const SceneProfiler& GetSceneProfiler() const noexcept { return *m_profiler; }

        void Close() noexcept;
        [[nodiscard]] Scene* GetCurrentScene() noexcept { return m_current.get(); }
        [[nodiscard]] const Scene* GetCurrentScene() const noexcept { return m_current.get(); }
    private:
        struct SceneDeleter
        {
            Engine::PoolAllocator* allocator = nullptr;
            void operator()(Scene* scene) const noexcept
            {
                if (!scene) return;
                scene->~Scene();
                allocator->deallocate(scene, sizeof(Scene), alignof(Scene));
            }
        };
        using ScenePtr = std::unique_ptr<Scene, SceneDeleter>;
        [[nodiscard]] ScenePtr AllocateScene();

        void BindCurrentScene() noexcept;
        void PublishActivated() noexcept;
        void PublishClosed() noexcept;
        void Transition(SceneLifecycleState next, const char* reason) noexcept;
        void RecordFailure(const char* reason, SceneLifecycleState restoreState) noexcept;
        Engine::PoolAllocator m_scenePool{sizeof(Scene), 2};
        ScenePtr m_current{nullptr, SceneDeleter{&m_scenePool}};
        SceneDependencyGraph m_dependencyGraph;
        SceneInstancingSystem m_instancing;
        SceneReferenceManager m_references;
        std::shared_ptr<SceneProfiler> m_profiler = std::make_shared<SceneProfiler>();
        std::string m_editorSandboxId;
        std::string m_editorSandboxBaseSceneId;
        std::uint64_t m_editorSandboxBaseGeneration = 0;
        std::uint64_t m_editorSandboxBaseChangeCursor = 0;
        void ClearEditorSandbox() noexcept;
        std::filesystem::path m_currentPath;
        Core::EventBus* m_events = nullptr;
        SceneLifecycleState m_state = SceneLifecycleState::Empty;
        std::uint64_t m_generation = 0;
        std::string m_lastError;
    };
}
