#pragma once
#include "GPlatform/Editor/ConfigurationEditorAdapter.hpp"
#include "GPlatform/Editor/GraphExplorerPanel.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Scene/TransformComponent.hpp"
#include "GPlatform/Scene/SceneCommandScheduler.hpp"
#include "GPlatform/Editor/AudioPreviewController.hpp"
#include "GPlatform/Core/Memory.hpp"
#include "GPlatform/Project/AssetPipeline.hpp"
#include "GPlatform/Project/AssetRegistry.hpp"
#include "GPlatform/Project/MediaLibraryService.hpp"
#include "GPlatform/Scene/World.hpp"
#include <vector>
#include <memory>
#include <cstdint>
#include <functional>
#include <optional>
#include "GPlatform/Renderer/D3D11Viewport.hpp"
#include "GPlatform/Modeling/Geometry/Mesh.hpp"
#include "GPlatform/Modeling/Geometry/MeshOperations.hpp"
#include <Windows.h>
#include <utility>
#include <commctrl.h>

namespace GPlatform::Editor
{
    class EditorPanels final
    {
    public:
        [[nodiscard]] bool Create(HWND parent, HINSTANCE instance);
        void Layout(const RECT& client);
        void AdvanceSponsorTicker(int clientWidth) noexcept;
        void RenderViewport(Scene::Scene* scene) noexcept;
        [[nodiscard]] Renderer::D3D11Viewport& GetD3D11Viewport() noexcept { return m_d3dViewport; }
        [[nodiscard]] Renderer::D3D11Viewport& GetVideoPreviewViewport() noexcept { return m_videoPreviewViewport; }
        void Shutdown() noexcept;
        void AttachConfigurationService(GPlatform::Configuration::ConfigurationService& service,
            GPlatform::Configuration::ConfigurationPrincipal principal)
        { m_configurationAdapter = std::make_unique<ConfigurationEditorAdapter>(service,std::move(principal)); }
        [[nodiscard]] ConfigurationEditorAdapter* GetConfigurationAdapter() noexcept { return m_configurationAdapter.get(); }
        void AttachDependencyGraphStore(GPlatform::DependencyGraph::SnapshotStore& store) { m_graphExplorerPanel.AttachStore(store); }
        void AttachDependencyGraphStore(GPlatform::DependencyGraph::SnapshotStore& store,const GPlatform::DependencyGraph::GraphPrincipal& principal,const GPlatform::DependencyGraph::SourceTrustPolicy& policy) { m_graphExplorerPanel.AttachStore(store,principal,policy); }
        [[nodiscard]] GPlatform::DependencyGraph::SnapshotStore& GetDependencyGraphStore() noexcept { return m_dependencyGraphStore; }
        void SetVSync(bool enabled) noexcept { m_d3dViewport.SetVSync(enabled); m_videoPreviewViewport.SetVSync(enabled); }
        [[nodiscard]] bool SetModelAsset(const std::string& guid, std::shared_ptr<const Project::MeshAsset> mesh) noexcept
        { return m_d3dViewport.SetModelAsset(guid, std::move(mesh)); }
        void ClearModelAssets() noexcept { m_d3dViewport.ClearModelAssets(); }
        [[nodiscard]] bool SetPreviewMesh(std::shared_ptr<const Project::MeshAsset> mesh) noexcept
        {
            return m_d3dViewport.SetPreviewMesh(std::move(mesh));
        }
        void RefreshHierarchy(const Scene::Scene* scene);
        void SetRuntime(Runtime::GameRuntime* runtime) noexcept { m_runtime = runtime; }
        // Schedules against the current editor/runtime scene. Jobs are cancelled
        // automatically when the active scene changes, preventing stale Scene references.
        [[nodiscard]] Scene::ScheduledCommandId ScheduleSceneCommandAt(
            Scene::SceneCommandScheduler::TimePoint dueTime, std::wstring instructions,
            Scene::Scene* scene,
            Scene::SceneCommandScheduler::Duration repeatInterval = Scene::SceneCommandScheduler::Duration::zero())
        {
            if (!scene) throw std::invalid_argument("A scheduled scene command requires an active scene.");
            if (m_scheduledCommandScene != scene ||
                m_scheduledCommandSceneId != scene->id ||
                m_scheduledCommandWorldId != scene->world.GetWorldId())
            {
                (void)m_commandScheduler.CancelAll();
                m_scheduledCommandScene = scene;
                m_scheduledCommandSceneId = scene->id;
                m_scheduledCommandWorldId = scene->world.GetWorldId();
            }
            return m_commandScheduler.ScheduleSceneCommandAt(
                dueTime, std::move(instructions), *scene, m_selectedEntity, repeatInterval);
        }
        [[nodiscard]] Scene::ScheduledCommandId ScheduleSceneCommandAtWallClock(
            std::chrono::system_clock::time_point dueTime, std::wstring instructions,
            Scene::Scene* scene,
            Scene::SceneCommandScheduler::Duration repeatInterval = Scene::SceneCommandScheduler::Duration::zero())
        {
            if (!scene) throw std::invalid_argument("A scheduled scene command requires an active scene.");
            if (m_scheduledCommandScene != scene ||
                m_scheduledCommandSceneId != scene->id ||
                m_scheduledCommandWorldId != scene->world.GetWorldId())
            {
                (void)m_commandScheduler.CancelAll();
                m_scheduledCommandScene = scene;
                m_scheduledCommandSceneId = scene->id;
                m_scheduledCommandWorldId = scene->world.GetWorldId();
            }
            return m_commandScheduler.ScheduleSceneCommandAtWallClock(
                dueTime, std::move(instructions), *scene, m_selectedEntity, repeatInterval);
        }
        template<class Rep, class Period>
        [[nodiscard]] Scene::ScheduledCommandId ScheduleSceneCommandAfter(
            std::chrono::duration<Rep, Period> delay, std::wstring instructions,
            Scene::Scene* scene,
            Scene::SceneCommandScheduler::Duration repeatInterval = Scene::SceneCommandScheduler::Duration::zero())
        {
            if (!scene) throw std::invalid_argument("A scheduled scene command requires an active scene.");
            if (m_scheduledCommandScene != scene ||
                m_scheduledCommandSceneId != scene->id ||
                m_scheduledCommandWorldId != scene->world.GetWorldId())
            {
                (void)m_commandScheduler.CancelAll();
                m_scheduledCommandScene = scene;
                m_scheduledCommandSceneId = scene->id;
                m_scheduledCommandWorldId = scene->world.GetWorldId();
            }
            return m_commandScheduler.ScheduleSceneCommandAfter(
                delay, std::move(instructions), *scene, m_selectedEntity, repeatInterval);
        }
        [[nodiscard]] bool CancelScheduledCommand(Scene::ScheduledCommandId id)
        { return m_commandScheduler.Cancel(id); }
        [[nodiscard]] bool PauseScheduledCommand(Scene::ScheduledCommandId id)
        { return m_commandScheduler.Pause(id); }
        [[nodiscard]] bool ResumeScheduledCommand(Scene::ScheduledCommandId id)
        { return m_commandScheduler.Resume(id); }
        [[nodiscard]] bool RescheduleScheduledCommand(
            Scene::ScheduledCommandId id, Scene::SceneCommandScheduler::TimePoint dueTime)
        { return m_commandScheduler.Reschedule(id, dueTime); }
        [[nodiscard]] bool GetScheduledCommand(
            Scene::ScheduledCommandId id, Scene::ScheduledCommandSnapshot& snapshot) const
        { return m_commandScheduler.Get(id, snapshot); }
        [[nodiscard]] std::vector<Scene::ScheduledCommandSnapshot> GetScheduledCommands() const
        { return m_commandScheduler.Snapshot(); }
        [[nodiscard]] std::size_t PumpScheduledCommands(Scene::Scene* activeScene)
        {
            if (m_scheduledCommandScene != activeScene ||
                (activeScene && (m_scheduledCommandSceneId != activeScene->id ||
                    m_scheduledCommandWorldId != activeScene->world.GetWorldId())))
            {
                (void)m_commandScheduler.CancelAll();
                m_scheduledCommandScene = activeScene;
                m_scheduledCommandSceneId = activeScene ? activeScene->id : std::string{};
                m_scheduledCommandWorldId = activeScene ? activeScene->world.GetWorldId() : 0;
            }
            return activeScene ? m_commandScheduler.Pump() : 0;
        }
        void StopAudioPreview() noexcept { (void)m_audioPreview.Stop(); }
        void SetAssetCatalog(const std::vector<Project::AssetRecord>& assets);
        void SetProjectAssetContext(const std::filesystem::path& projectRoot, const std::filesystem::path& assetDirectory, Project::AssetRegistry* registry) noexcept;
        [[nodiscard]] bool HandleNotify(const NMHDR* notification, Scene::Scene* scene);
        [[nodiscard]] std::optional<std::string> TakeTimelineDragAsset() noexcept;
        [[nodiscard]] bool HandleCommand(WPARAM wParam, LPARAM lParam, Scene::Scene* scene, Core::LinearArena* scratchMemory = nullptr);
        [[nodiscard]] Scene::EntityId GetSelectedEntity() const noexcept { return m_selectedEntity; }
        [[nodiscard]] std::string GetSelectedAudioSourceId() const;
        [[nodiscard]] bool SelectAudioSource(const Scene::Scene* scene, Scene::EntityId entity, const std::string& sourceId);
        [[nodiscard]] bool Undo(Scene::Scene* scene);
        [[nodiscard]] bool Redo(Scene::Scene* scene);

    private:
        static LRESULT CALLBACK InspectorPanelSubclassProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR subclassId, DWORD_PTR referenceData);
        std::unique_ptr<ConfigurationEditorAdapter> m_configurationAdapter;
        HWND m_parent = nullptr;
        HWND m_hierarchy = nullptr;
        HWND m_assetBrowser = nullptr;
        HWND m_assetSearch = nullptr;
        HWND m_assetTypeFilter = nullptr;
        HWND m_assetSort = nullptr;
        HWND m_assetViewTrashButton = nullptr;
        HWND m_assetImportButton = nullptr;
        HWND m_assetRenameButton = nullptr;
        HWND m_assetCopyButton = nullptr;
        HWND m_assetTrashButton = nullptr;
        HWND m_assetRestoreButton = nullptr;
        HWND m_assetMoveButton = nullptr;
        HWND m_assetStatus = nullptr;
        std::unique_ptr<Project::MediaLibraryService> m_mediaLibrary;
        std::string m_lastTrashedAssetId;
        bool m_showingTrash = false;
        std::vector<Project::TrashRecord> m_trashRecords;
        std::vector<Project::AssetRecord> m_assetRecords;
        std::optional<std::string> m_timelineDragAsset;
        std::filesystem::path m_projectRoot;
        std::filesystem::path m_assetDirectory;
        Project::AssetRegistry* m_assetRegistry = nullptr;
        HWND m_inspector = nullptr;
        HWND m_nameLabel = nullptr;
        HWND m_nameEdit = nullptr;
        HWND m_positionLabels[3]{};
        HWND m_positionEdits[3]{};
        HWND m_rotationLabels[3]{};
        HWND m_rotationEdits[3]{};
        HWND m_scaleLabels[3]{};
        HWND m_scaleEdits[3]{};
        HWND m_applyButton = nullptr;
        HWND m_audioStatus = nullptr;
        HWND m_audioDisplayNameEdit = nullptr;
        HWND m_audioMinDistanceEdit = nullptr;
        HWND m_audioMaxDistanceEdit = nullptr;
        HWND m_audioDopplerEdit = nullptr;
        HWND m_audioPriorityEdit = nullptr;
        HWND m_audioSpatialBlendEdit = nullptr;
        HWND m_audioPlayOnAwakeCheck = nullptr;
        HWND m_audioVolumeEdit = nullptr;
        HWND m_audioPitchEdit = nullptr;
        HWND m_audioLoopCheck = nullptr;
        HWND m_audioSpatialCheck = nullptr;
        HWND m_audioApplyButton = nullptr;
        HWND m_audioPreviewButton = nullptr;
        HWND m_audioStopButton = nullptr;
        HWND m_audioSourceList = nullptr;
        HWND m_audioPlaybackStatus = nullptr;
        HWND m_audioSeekEdit = nullptr;
        HWND m_audioSeekButton = nullptr;
        HWND m_audioBusCombo = nullptr;
        HWND m_audioPlayButton = nullptr;
        HWND m_audioPauseButton = nullptr;
        HWND m_audioResumeButton = nullptr;
        HWND m_audioRestartButton = nullptr;
        std::size_t m_selectedAudioSourceIndex = 0;
        std::uint64_t m_audioSourceSerial = 1;
        std::optional<Scene::TransformComponent> m_transformClipboard;
        bool m_refreshingAudioSourceList = false;
        bool m_refreshingHierarchy = false;
        struct InspectorEditTarget
        {
            Scene::EntityHandle entity;
            std::string sceneId;
            std::string audioSourceId;
            std::uint64_t selectionRevision = 0;
            bool valid = false;
        };
        InspectorEditTarget m_inspectorEditTarget;
        std::uint64_t m_selectionRevision = 0;

        struct UndoCommand
        {
            std::wstring label;
            std::function<bool(Scene::Scene&)> undo;
            std::function<bool(Scene::Scene&)> redo;
        };
        std::vector<UndoCommand> m_undoHistory;
        std::vector<UndoCommand> m_redoHistory;
        void RecordUndo(Scene::Scene& scene, UndoCommand command);
        std::string m_historySceneId;
        std::uint64_t m_historyWorldId = 0;

        HWND m_sponsorPanel = nullptr;
        HWND m_sponsorTitle = nullptr;
        HWND m_sponsorLinks[3]{};
        HWND m_promptPanel = nullptr;
        HWND m_promptTitle = nullptr;
        HWND m_promptEdit = nullptr;
        HWND m_promptApply = nullptr;
        HWND m_promptClear = nullptr;
        HWND m_promptStatus = nullptr;
        HWND m_showcasePanel = nullptr;
        HWND m_gameCards[3]{};
        HWND m_viewportPanel = nullptr;
        HWND m_viewportTitle = nullptr;
        HWND m_viewportStatus = nullptr;
        HWND m_videoPreviewTitle = nullptr;
        HWND m_videoPreviewStatus = nullptr;
        HWND m_videoPreviewPanel = nullptr;
        HWND m_modelingTools[13]{};
        Modeling::Mesh m_modelingMesh;
        HWND m_runtimePanel = nullptr;
        HWND m_runtimeTitle = nullptr;
        HWND m_runtimeStatus = nullptr;
        HWND m_runtimeStart = nullptr;
        HWND m_runtimeStop = nullptr;
        HWND m_graphExplorerButton = nullptr;

        int m_sponsorOffset = 0;
        Renderer::D3D11Viewport m_d3dViewport;
        Renderer::D3D11Viewport m_videoPreviewViewport;
        Scene::SceneCommandScheduler m_commandScheduler;
        Scene::Scene* m_scheduledCommandScene = nullptr;
        std::string m_scheduledCommandSceneId;
        std::uint64_t m_scheduledCommandWorldId = 0;
        Scene::EntityId m_selectedEntity = 0;
        std::uint64_t m_selectedWorldId = 0;
        Runtime::GameRuntime* m_runtime = nullptr;
        Scene::Scene* m_currentScene = nullptr;
        GPlatform::DependencyGraph::SnapshotStore m_dependencyGraphStore;
        GraphExplorerPanel m_graphExplorerPanel;
        AudioPreviewController m_audioPreview;
        std::vector<std::string> m_contextAudioAssetGuids;
        void RefreshInspector(const Scene::Scene* scene);
        [[nodiscard]] bool PreviewSelectedAudio(const Scene::Scene* scene);
        [[nodiscard]] bool ControlSelectedAudio(const Scene::Scene* scene, Runtime::RuntimeAudioTransportCommand command);
        [[nodiscard]] bool SeekSelectedAudio(const Scene::Scene* scene, std::uint64_t frame);
        void RefreshAudioPlaybackState(const Scene::Scene* scene);
        void ShowObjectContextMenu(Scene::Scene* scene, Scene::EntityId entity, POINT screenPoint);
    };
}
