#include "GPlatform/Editor/EditorPanels.hpp"
#include "GPlatform/Editor/Theme.hpp"
#include "GPlatform/Editor/ThemeLayout.hpp"
#include "GPlatform/Scene/SceneCommandProcessor.hpp"
#include "GPlatform/Transform/TransformSystem.hpp"
#include "GPlatform/Modeling/Geometry/MeshSerializer.hpp"
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <cstdlib>
#include <string>
#include <cwchar>
#include <iterator>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace GPlatform::Editor
{
    namespace
    {
        constexpr int InspectorNameId = 4101;
        constexpr int InspectorXId = 4102;
        constexpr int InspectorYId = 4103;
        constexpr int InspectorZId = 4104;
        constexpr int InspectorApplyId = 4105;
        constexpr int SponsorLinkBaseId = 4300;
        constexpr int PromptApplyId = 4401;
        constexpr int PromptClearId = 4402;
        constexpr int AssetBrowserId = 4501;
        constexpr int AssetImportId = 4502, AssetRenameId = 4503, AssetCopyId = 4504, AssetTrashId = 4505, AssetRestoreId = 4506, AssetMoveId = 4507;
        constexpr int AssetSearchId = 4508, AssetTypeFilterId = 4509, AssetSortId = 4510, AssetViewTrashId = 4511;
        constexpr int GraphExplorerButtonId = 4701;
        constexpr int ModelingToolBaseId = 4601;
        constexpr int ModelingToolCount = 13;
        constexpr int ContextSelectId = 5101, ContextRenameId = 5102, ContextDuplicateId = 5103;
        constexpr int ContextDeleteId = 5104, ContextCreateChildId = 5105;
        constexpr int ContextToggleEnabledId = 5107, ContextRemoveAudioId = 5110;
        constexpr int ContextPreviewAudioId = 5111, ContextStopPreviewId = 5112;
        constexpr int ContextAudioAssetBaseId = 5200;
        constexpr int ContextAddAudioSourceId = 5113;
        constexpr int ContextResetPositionId = 5114, ContextResetRotationId = 5115, ContextResetScaleId = 5116;
        constexpr int ContextResetTransformId = 5117, ContextCopyTransformId = 5118, ContextPasteTransformId = 5119;
        constexpr int ContextCopyPositionId = 5120, ContextCopyRotationId = 5121, ContextCopyScaleId = 5122;
        constexpr int ContextPastePositionId = 5123, ContextPasteRotationId = 5124, ContextPasteScaleId = 5125;
        constexpr int InspectorAudioVolumeId = 4110, InspectorAudioPitchId = 4111;
        constexpr int InspectorAudioLoopId = 4112, InspectorAudioSpatialId = 4113;
        constexpr int InspectorAudioApplyId = 4114, InspectorAudioPreviewId = 4115, InspectorAudioStopId = 4116;
        constexpr int InspectorAudioPlayId = 4117, InspectorAudioPauseId = 4118, InspectorAudioResumeId = 4119, InspectorAudioRestartId = 4120;
        constexpr int InspectorAudioSeekEditId = 4122, InspectorAudioSeekButtonId = 4123, InspectorAudioBusId = 4124;
        constexpr int InspectorAudioDisplayNameId = 4140, InspectorAudioMinDistanceId = 4141;
        constexpr int InspectorAudioMaxDistanceId = 4142, InspectorAudioDopplerId = 4143;
        constexpr int InspectorAudioPriorityId = 4144, InspectorAudioPlayOnAwakeId = 4145;
        constexpr int InspectorAudioSpatialBlendId = 4146;
        constexpr int ContextDetachParentId = 5126;
        constexpr int InspectorRotationXId = 4130, InspectorRotationYId = 4131, InspectorRotationZId = 4132;
        constexpr int InspectorScaleXId = 4133, InspectorScaleYId = 4134, InspectorScaleZId = 4135;

        const wchar_t* AssetTypeName(const Project::AssetType type)
        {
            switch (type)
            {
            case Project::AssetType::Model: return L"Model";
            case Project::AssetType::Material: return L"Material";
            case Project::AssetType::Texture: return L"Texture";
            case Project::AssetType::Audio: return L"Audio";
            case Project::AssetType::Shader: return L"Shader";
            case Project::AssetType::NativeMesh: return L"Native Mesh";
            case Project::AssetType::Video: return L"Video";
            default: return L"Unknown";
            }
        }

        std::wstring FromUtf8(const std::string& value)
        {
            if (value.empty()) return {};
            const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0);
            if (size <= 0) return L"";
            std::wstring result(static_cast<std::size_t>(size), L'\0');
            MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), size);
            return result;
        }

        std::string ToUtf8(const std::wstring& value)
        {
            if (value.empty()) return {};
            const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
            if (size <= 0) return {};
            std::string result(static_cast<std::size_t>(size), '\0');
            WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), size, nullptr, nullptr);
            return result;
        }

        void SetListViewItemTextW(HWND list, int row, int subItem, wchar_t* text)
        {
            LVITEMW item{};
            item.iSubItem = subItem;
            item.pszText = text;
            SendMessageW(list, LVM_SETITEMTEXTW, static_cast<WPARAM>(row),
                reinterpret_cast<LPARAM>(&item));
        }

        HWND MakeControl(DWORD exStyle, const wchar_t* className, const wchar_t* text,
            DWORD style, int x, int y, int width, int height, HWND parent, int id, HINSTANCE instance)
        {
            return CreateWindowExW(exStyle, className, text, style, x, y, width, height,
                parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
        }

        HWND MakeLabel(HWND parent, HINSTANCE instance, const wchar_t* text, int id = 0, DWORD extra = 0)
        {
            return MakeControl(0, L"STATIC", text, WS_CHILD | WS_VISIBLE | SS_LEFT | extra,
                0, 0, 100, 24, parent, id, instance);
        }
        std::string AudioSourcePreviewKey(const Scene::World& world, Scene::EntityId entity,
            const std::string& sourceId)
        {
            const auto handle = world.GetHandle(entity);
            if (!handle || sourceId.empty()) return {};
            return std::to_string(handle.world) + ":" + std::to_string(handle.id) + ":" +
                std::to_string(handle.generation) + ":" + sourceId;
        }
        bool HasUniqueAudioSourceId(const Scene::AudioSourceComponent& component, std::size_t index)
        {
            if (index >= component.sources.size() || component.sources[index].sourceId.empty()) return false;
            const auto& id = component.sources[index].sourceId;
            for (std::size_t i = 0; i < component.sources.size(); ++i)
                if (i != index && component.sources[i].sourceId == id) return false;
            return true;
        }
        struct EntityStateSnapshot
        {
            Scene::EntityHandle handle;
            Scene::EntityId id = 0;
            Scene::EntityId parent = 0;
            std::string name;
            bool enabled = true;
            std::unique_ptr<Scene::World> components;
        };

        struct EntityTreeSnapshot
        {
            struct Node { Scene::EntityId id = 0; Scene::EntityId parent = 0; std::string name; bool enabled = true; };
            Scene::EntityId root = 0;
            Scene::EntityId externalParent = 0;
            std::vector<Node> nodes;
            std::unique_ptr<Scene::World> components;
        };

        std::shared_ptr<EntityStateSnapshot> CaptureEntityState(const Scene::World& world, Scene::EntityId id)
        {
            const auto* entity = world.FindEntity(id);
            if (!entity) return {};
            try
            {
                auto snapshot = std::make_shared<EntityStateSnapshot>();
                snapshot->handle = world.GetHandle(id);
                snapshot->id = id;
                snapshot->parent = world.GetParent(id);
                snapshot->name = entity->name;
                snapshot->enabled = entity->enabled;
                snapshot->components = std::make_unique<Scene::World>();
                (void)snapshot->components->CreateEntity(entity->name, id);
                if (!world.CopyEntityComponentsTo(id, *snapshot->components, id))
                    return {};
                return snapshot;
            }
            catch (...) { return {}; }
        }

        bool RestoreEntityState(Scene::Scene& scene, const EntityStateSnapshot& snapshot)
        {
            try
            {
                if (!scene.world.IsAlive(snapshot.handle)) return false;
                auto* entity = scene.world.FindEntity(snapshot.id);
                if (!entity) return false;
                entity->name = snapshot.name;
                entity->enabled = snapshot.enabled;
                if (!snapshot.components ||
                    !scene.world.ReplaceEntityComponentsFrom(snapshot.id, *snapshot.components, snapshot.id))
                    return false;
                if (scene.world.GetParent(snapshot.id) != snapshot.parent &&
                    !scene.world.SetParent(snapshot.id, snapshot.parent)) return false;
                scene.world.NotifyEntityChanged(snapshot.id);
                return true;
            }
            catch (...) { return false; }
        }

        std::shared_ptr<EntityTreeSnapshot> CaptureEntityTree(const Scene::World& world, Scene::EntityId root)
        {
            if (!world.FindEntity(root)) return {};
            try
            {
            auto snapshot = std::make_shared<EntityTreeSnapshot>();
            snapshot->root = root;
            snapshot->externalParent = world.GetParent(root);
            snapshot->components = std::make_unique<Scene::World>();
            std::function<bool(Scene::EntityId, Scene::EntityId)> capture =
                [&](Scene::EntityId id, Scene::EntityId parent) -> bool
            {
                const auto* entity = world.FindEntity(id);
                if (!entity) return false;
                (void)snapshot->components->CreateEntity(entity->name, id);
                if (!world.CopyEntityComponentsTo(id, *snapshot->components, id)) return false;
                auto* copy = snapshot->components->FindEntity(id);
                if (!copy) return false;
                copy->enabled = entity->enabled;
                snapshot->nodes.push_back({id, parent, entity->name, entity->enabled});
                for (const auto child : world.GetChildren(id))
                    if (!capture(child, id)) return false;
                return true;
            };
            if (!capture(root, 0)) return {};
            for (const auto& node : snapshot->nodes)
                if (node.parent && !snapshot->components->SetParent(node.id, node.parent)) return {};
            return snapshot;
            }
            catch (...) { return {}; }
        }

        bool RestoreEntityTree(Scene::World& world, const EntityTreeSnapshot& snapshot)
        {
            if (!snapshot.components || snapshot.nodes.empty() || snapshot.root == 0) return false;
            for (const auto& node : snapshot.nodes)
                if (world.FindEntity(node.id)) return false;
            try
            {
                for (const auto& node : snapshot.nodes)
                {
                    const auto created = world.CreateEntity(node.name, node.id);
                    if (created != node.id) throw std::runtime_error("Entity ID could not be restored.");
                    if (!world.CopyEntityComponentsTo(node.id, *snapshot.components, node.id))
                        throw std::runtime_error("Entity component snapshot could not be restored.");
                    if (auto* entity = world.FindEntity(node.id)) entity->enabled = node.enabled;
                }
                for (const auto& node : snapshot.nodes)
                    if (node.parent && !world.SetParent(node.id, node.parent))
                        throw std::runtime_error("Entity hierarchy snapshot could not be restored.");
                if (snapshot.externalParent)
                {
                    if (!world.FindEntity(snapshot.externalParent) ||
                        !world.SetParent(snapshot.root, snapshot.externalParent))
                        throw std::runtime_error("External parent could not be restored.");
                }
            }
            catch (...)
            {
                for (auto node = snapshot.nodes.rbegin(); node != snapshot.nodes.rend(); ++node)
                    if (world.FindEntity(node->id)) (void)world.DestroyEntity(node->id);
                return false;
            }
            return true;
        }
    }

    LRESULT CALLBACK EditorPanels::InspectorPanelSubclassProc(HWND window, UINT message,
        WPARAM wParam, LPARAM lParam, UINT_PTR subclassId, DWORD_PTR referenceData)
    {
        (void)referenceData;
        if (message == WM_COMMAND || message == WM_NOTIFY)
            return SendMessageW(GetParent(window), message, wParam, lParam);
        if (message == WM_NCDESTROY)
            RemoveWindowSubclass(window, InspectorPanelSubclassProc, subclassId);
        return DefSubclassProc(window, message, wParam, lParam);
    }

    bool EditorPanels::Create(HWND parent, HINSTANCE instance)
    {
        m_parent = parent;
        m_d3dViewport.SetEntitySelectionCallback([this](Scene::EntityId entity)
        {
            if (m_selectedEntity != entity) (void)m_audioPreview.Stop();
            if (m_selectedEntity != entity) m_selectedAudioSourceIndex = 0;
            m_selectedEntity = entity;
            m_d3dViewport.SetSelectedEntity(entity);
            if (m_currentScene) RefreshHierarchy(m_currentScene);
        });
        m_d3dViewport.SetEntityTransformChangedCallback([this](Scene::EntityId entity,
            const Scene::TransformComponent& beforeTransform, const Scene::TransformComponent& afterTransform)
        {
            if (!m_currentScene || m_currentScene->world.GetWorldId() != m_selectedWorldId ||
                !m_currentScene->world.FindEntity(entity)) return;
            const auto targetHandle = m_currentScene->world.GetHandle(entity);
            if (!targetHandle) return;
            RecordUndo(*m_currentScene, UndoCommand{L"Transform Object",
                [targetHandle, entity, beforeTransform](Scene::Scene& target)
                {
                    if (!target.world.IsAlive(targetHandle)) return false;
                    target.world.AddComponent<Scene::TransformComponent>(entity, beforeTransform);
                    target.world.NotifyEntityChanged(entity);
                    return true;
                },
                [targetHandle, entity, afterTransform](Scene::Scene& target)
                {
                    if (!target.world.IsAlive(targetHandle)) return false;
                    target.world.AddComponent<Scene::TransformComponent>(entity, afterTransform);
                    target.world.NotifyEntityChanged(entity);
                    return true;
                }});
            m_currentScene->dirty = true;
            RefreshInspector(m_currentScene);
        });
        m_d3dViewport.SetEntityContextCallback([this](Scene::EntityId entity, POINT screenPoint)
        {
            if (m_runtime && m_runtime->IsPlaying()) return;
            if (m_currentScene) ShowObjectContextMenu(m_currentScene, entity, screenPoint);
        });
        INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_TREEVIEW_CLASSES | ICC_LISTVIEW_CLASSES};
        if (!InitCommonControlsEx(&controls)) return false;

        m_sponsorPanel = MakeControl(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
            0, 0, 100, 44, parent, 4210, instance);
        m_sponsorTitle = MakeLabel(parent, instance, L"GPLATFORM PARTNERS");
        const wchar_t* sponsorNames[]{L"[ Sponsor One ]", L"[ Sponsor Two ]", L"[ Become a Sponsor ]"};
        for (int i = 0; i < 3; ++i)
            m_sponsorLinks[i] = MakeLabel(parent, instance, sponsorNames[i], SponsorLinkBaseId + i, SS_NOTIFY);

        m_promptPanel = MakeControl(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
            0, 0, 100, 130, parent, 4211, instance);
        m_promptTitle = MakeLabel(parent, instance, L"DESCRIBE YOUR GAME  /  NATURAL LANGUAGE WORKSPACE");
        m_promptEdit = MakeControl(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL,
            0, 0, 500, 76, parent, 4400, instance);
        m_promptApply = MakeControl(0, L"BUTTON", L"Apply Instructions",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 150, 30, parent, PromptApplyId, instance);
        m_promptClear = MakeControl(0, L"BUTTON", L"Clear",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 80, 30, parent, PromptClearId, instance);
        m_promptStatus = MakeLabel(parent, instance,
            L"AI provider is not configured. No AI-generated changes will be applied until a provider is connected.");

        m_showcasePanel = MakeControl(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
            0, 0, 100, 94, parent, 4212, instance);
        const wchar_t* games[]{
            L"[ GOLD ]  #1  FEATURED GAME  -  Sample project",
            L"[ SILVER ]  #2  FEATURED GAME  -  Sample project",
            L"[ BRONZE ]  #3  FEATURED GAME  -  Sample project"
        };
        for (int i = 0; i < 3; ++i)
            m_gameCards[i] = MakeLabel(parent, instance, games[i]);

        m_hierarchy = MakeControl(WS_EX_CLIENTEDGE, WC_TREEVIEWW, L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | TVS_HASLINES | TVS_LINESATROOT | TVS_SHOWSELALWAYS | TVS_EDITLABELS,
            0, 0, 220, 400, parent, 4201, instance);
        m_assetSearch = MakeControl(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 90, 22, parent, AssetSearchId, instance);
        m_assetTypeFilter = MakeControl(0, WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, 0, 0, 90, 180, parent, AssetTypeFilterId, instance);
        m_assetSort = MakeControl(0, WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, 0, 0, 90, 180, parent, AssetSortId, instance);
        m_assetViewTrashButton = MakeControl(0, L"BUTTON", L"View Trash", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 60, 24, parent, AssetViewTrashId, instance);
        if (m_assetTypeFilter) { for (const wchar_t* label : {L"All types", L"Models", L"Materials", L"Textures", L"Audio", L"Shaders", L"Native meshes", L"Video"}) SendMessageW(m_assetTypeFilter, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label)); SendMessageW(m_assetTypeFilter, CB_SETCURSEL, 0, 0); }
        if (m_assetSort) { for (const wchar_t* label : {L"Name ↑", L"Type ↑", L"Size ↑", L"Modified ↑", L"Duration ↑", L"Name ↓", L"Type ↓", L"Size ↓", L"Modified ↓", L"Duration ↓"}) SendMessageW(m_assetSort, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label)); SendMessageW(m_assetSort, CB_SETCURSEL, 0, 0); }
        m_assetImportButton = MakeControl(0, L"BUTTON", L"Import", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 48, 24, parent, AssetImportId, instance);
        m_assetRenameButton = MakeControl(0, L"BUTTON", L"Rename", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 48, 24, parent, AssetRenameId, instance);
        m_assetCopyButton = MakeControl(0, L"BUTTON", L"Copy", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 48, 24, parent, AssetCopyId, instance);
        m_assetTrashButton = MakeControl(0, L"BUTTON", L"Trash", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 48, 24, parent, AssetTrashId, instance);
        m_assetRestoreButton = MakeControl(0, L"BUTTON", L"Restore", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 48, 24, parent, AssetRestoreId, instance);
        m_assetMoveButton = MakeControl(0, L"BUTTON", L"Move", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 48, 24, parent, AssetMoveId, instance);
        m_assetStatus = MakeLabel(parent, instance, L"Media library is not connected.");
        m_assetBrowser = MakeControl(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SHOWSELALWAYS,
            0, 0, 220, 200, parent, AssetBrowserId, instance);
        if (m_assetBrowser)
        {
            LVCOLUMNW column{};
            column.mask = LVCF_TEXT | LVCF_WIDTH;
            column.pszText = const_cast<wchar_t*>(L"Asset");
            column.cx = 125;
            ListView_InsertColumn(m_assetBrowser, 0, &column);
            column.pszText = const_cast<wchar_t*>(L"Type");
            column.cx = 65;
            ListView_InsertColumn(m_assetBrowser, 1, &column);
            column.pszText = const_cast<wchar_t*>(L"Size");
            column.cx = 70;
            ListView_InsertColumn(m_assetBrowser, 2, &column);
            column.pszText = const_cast<wchar_t*>(L"Duration");
            column.cx = 75;
            ListView_InsertColumn(m_assetBrowser, 3, &column);
            column.pszText = const_cast<wchar_t*>(L"Dimensions");
            column.cx = 82;
            ListView_InsertColumn(m_assetBrowser, 4, &column);
            ListView_SetExtendedListViewStyle(m_assetBrowser, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        }
        const bool viewportCreated = m_d3dViewport.Create(parent, instance);
        const bool videoPreviewCreated = m_videoPreviewViewport.Create(parent, instance);
        m_viewportPanel = m_d3dViewport.GetWindow();
        m_videoPreviewPanel = m_videoPreviewViewport.GetWindow();
        if (!m_viewportPanel)
            m_viewportPanel = MakeControl(WS_EX_CLIENTEDGE, L"STATIC", L"",
                WS_CHILD | WS_VISIBLE | SS_BLACKRECT, 0, 0, 600, 400, parent, 4220, instance);
        m_viewportTitle = MakeLabel(parent, instance, L"SCENE VIEWPORT  |  DIRECT3D 11");
        m_viewportStatus = MakeLabel(parent, instance,
            viewportCreated ? L"Live scene - drag to orbit, mouse wheel to zoom" :
                L"Direct3D 11 initialization failed. Check graphics driver support.");
        m_videoPreviewTitle = MakeLabel(parent, instance, L"TIMELINE VIDEO PREVIEW  |  COMPOSITED OUTPUT");
        m_videoPreviewStatus = MakeLabel(parent, instance,
            videoPreviewCreated ? L"Independent D3D11 preview surface - waiting for timeline frames" :
                L"Timeline preview surface initialization failed.");
        const wchar_t* modelingLabels[]{L"Vertex",L"Edge",L"Face",L"Move",L"Rotate",L"Scale",L"Add Cube",L"Extrude",L"Inset",L"Bevel",L"Loop Cut",L"Save Mesh",L"Load Mesh"};
        for (int i=0;i<ModelingToolCount;++i)
            m_modelingTools[i]=MakeControl(0,L"BUTTON",modelingLabels[i],
                WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,76,26,parent,ModelingToolBaseId+i,instance);
        (void)m_d3dViewport.SetModelingMesh(nullptr);

        m_runtimePanel = MakeControl(WS_EX_CLIENTEDGE, L"STATIC", L"",
            WS_CHILD | WS_VISIBLE | SS_OWNERDRAW, 0, 0, 230, 400, parent, 4221, instance);
        m_runtimeTitle = MakeLabel(parent, instance, L"WINDOWS GAME PREVIEW");
        m_runtimeStatus = MakeLabel(parent, instance,
            L"No game runtime target is configured. Editor viewport and exported game are separate targets.");
        m_runtimeStart = MakeControl(0, L"BUTTON", L"Start Game",
            WS_CHILD | WS_VISIBLE | WS_DISABLED | BS_PUSHBUTTON, 0, 0, 100, 28, parent, 4222, instance);
        m_runtimeStop = MakeControl(0, L"BUTTON", L"Stop Game",
            WS_CHILD | WS_VISIBLE | WS_DISABLED | BS_PUSHBUTTON, 0, 0, 100, 28, parent, 4223, instance);
        m_graphExplorerButton = MakeControl(0, L"BUTTON", L"Dependency Graph",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 190, 28, parent, GraphExplorerButtonId, instance);
        if (!m_graphExplorerPanel.Create(parent, instance)) return false;
        m_graphExplorerPanel.AttachStore(m_dependencyGraphStore);

        m_inspector = MakeControl(WS_EX_CLIENTEDGE, L"STATIC", L"",
            WS_CHILD | WS_VISIBLE | SS_OWNERDRAW, 0, 0, 290, 190, parent, 4202, instance);
        if (!m_inspector || !SetWindowSubclass(m_inspector, InspectorPanelSubclassProc, 1,
            reinterpret_cast<DWORD_PTR>(this))) return false;
        m_nameLabel = MakeControl(0, L"STATIC", L"Entity Name",
            WS_CHILD | WS_VISIBLE, 0, 0, 110, 22, m_inspector, 0, instance);
        m_nameEdit = MakeControl(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 170, 24, m_inspector, InspectorNameId, instance);

        const wchar_t* axes[]{L"X", L"Y", L"Z"};
        const int positionIds[]{InspectorXId, InspectorYId, InspectorZId};
        const int rotationIds[]{InspectorRotationXId, InspectorRotationYId, InspectorRotationZId};
        const int scaleIds[]{InspectorScaleXId, InspectorScaleYId, InspectorScaleZId};
        for (int i = 0; i < 3; ++i)
        {
            const std::wstring positionLabel = L"Pos " + std::wstring(axes[i]);
            const std::wstring rotationLabel = L"Rot " + std::wstring(axes[i]);
            const std::wstring scaleLabel = L"Scale " + std::wstring(axes[i]);
            m_positionLabels[i] = MakeControl(0, L"STATIC", positionLabel.c_str(), WS_CHILD | WS_VISIBLE, 0, 0, 72, 20, m_inspector, 0, instance);
            m_positionEdits[i] = MakeControl(WS_EX_CLIENTEDGE, L"EDIT", L"0",
                WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 72, 24, m_inspector, positionIds[i], instance);
            m_rotationLabels[i] = MakeControl(0, L"STATIC", rotationLabel.c_str(), WS_CHILD | WS_VISIBLE, 0, 0, 72, 20, m_inspector, 0, instance);
            m_rotationEdits[i] = MakeControl(WS_EX_CLIENTEDGE, L"EDIT", L"0",
                WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 72, 24, m_inspector, rotationIds[i], instance);
            m_scaleLabels[i] = MakeControl(0, L"STATIC", scaleLabel.c_str(), WS_CHILD | WS_VISIBLE, 0, 0, 72, 20, m_inspector, 0, instance);
            m_scaleEdits[i] = MakeControl(WS_EX_CLIENTEDGE, L"EDIT", L"1",
                WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 72, 24, m_inspector, scaleIds[i], instance);
        }
        m_applyButton = MakeControl(0, L"BUTTON", L"Apply Transform",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 140, 28, m_inspector, InspectorApplyId, instance);
        m_audioStatus = MakeControl(0, L"STATIC", L"No Audio Source - use right-click > Audio to assign a clip",
            WS_CHILD | WS_VISIBLE | SS_LEFT, 12, 232, 256, 18, m_inspector, 0, instance);
        m_audioDisplayNameEdit = MakeControl(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 12, 252, 252, 24, m_inspector, InspectorAudioDisplayNameId, instance);
        MakeControl(0, L"STATIC", L"Volume", WS_CHILD | WS_VISIBLE, 12, 282, 54, 22, m_inspector, 0, instance);
        m_audioVolumeEdit = MakeControl(WS_EX_CLIENTEDGE, L"EDIT", L"1.0",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 70, 280, 70, 24, m_inspector, InspectorAudioVolumeId, instance);
        MakeControl(0, L"STATIC", L"Pitch", WS_CHILD | WS_VISIBLE, 150, 282, 42, 22, m_inspector, 0, instance);
        m_audioPitchEdit = MakeControl(WS_EX_CLIENTEDGE, L"EDIT", L"1.0",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 194, 280, 70, 24, m_inspector, InspectorAudioPitchId, instance);
        m_audioLoopCheck = MakeControl(0, L"BUTTON", L"Loop", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
            12, 310, 78, 24, m_inspector, InspectorAudioLoopId, instance);
        m_audioSpatialCheck = MakeControl(0, L"BUTTON", L"3D Spatial", WS_CHILD | BS_AUTOCHECKBOX,
            94, 310, 92, 24, m_inspector, InspectorAudioSpatialId, instance);
        m_audioPlayOnAwakeCheck = MakeControl(0, L"BUTTON", L"Play On Awake", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
            188, 310, 90, 24, m_inspector, InspectorAudioPlayOnAwakeId, instance);
        MakeControl(0, L"STATIC", L"Min", WS_CHILD | WS_VISIBLE, 12, 338, 30, 20, m_inspector, 0, instance);
        m_audioMinDistanceEdit = MakeControl(WS_EX_CLIENTEDGE, L"EDIT", L"1", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            42, 336, 48, 24, m_inspector, InspectorAudioMinDistanceId, instance);
        MakeControl(0, L"STATIC", L"Max", WS_CHILD | WS_VISIBLE, 96, 338, 30, 20, m_inspector, 0, instance);
        m_audioMaxDistanceEdit = MakeControl(WS_EX_CLIENTEDGE, L"EDIT", L"100", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            126, 336, 48, 24, m_inspector, InspectorAudioMaxDistanceId, instance);
        MakeControl(0, L"STATIC", L"Doppler", WS_CHILD | WS_VISIBLE, 180, 338, 48, 20, m_inspector, 0, instance);
        m_audioDopplerEdit = MakeControl(WS_EX_CLIENTEDGE, L"EDIT", L"1", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            228, 336, 42, 24, m_inspector, InspectorAudioDopplerId, instance);
        MakeControl(0, L"STATIC", L"Priority", WS_CHILD | WS_VISIBLE, 12, 366, 48, 20, m_inspector, 0, instance);
        m_audioPriorityEdit = MakeControl(WS_EX_CLIENTEDGE, L"EDIT", L"1", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            62, 364, 48, 24, m_inspector, InspectorAudioPriorityId, instance);
        MakeControl(0, L"STATIC", L"Spatial Blend (0=2D, 1=3D)", WS_CHILD | WS_VISIBLE, 12, 394, 190, 20, m_inspector, 0, instance);
        m_audioSpatialBlendEdit = MakeControl(WS_EX_CLIENTEDGE, L"EDIT", L"0", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            204, 392, 66, 24, m_inspector, InspectorAudioSpatialBlendId, instance);
        m_audioBusCombo = MakeControl(0, WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
            12, 420, 252, 180, m_inspector, InspectorAudioBusId, instance);
        m_audioApplyButton = MakeControl(0, L"BUTTON", L"Apply Audio",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 12, 354, 92, 26, m_inspector, InspectorAudioApplyId, instance);
        m_audioPreviewButton = MakeControl(0, L"BUTTON", L"Preview",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 112, 354, 72, 26, m_inspector, InspectorAudioPreviewId, instance);
        m_audioStopButton = MakeControl(0, L"BUTTON", L"Stop Source",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 192, 354, 72, 26, m_inspector, InspectorAudioStopId, instance);
        m_audioSeekEdit = MakeControl(WS_EX_CLIENTEDGE, L"EDIT", L"0", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            12, 382, 150, 24, m_inspector, InspectorAudioSeekEditId, instance);
        m_audioSeekButton = MakeControl(0, L"BUTTON", L"Seek (PCM frame)",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 168, 382, 96, 24, m_inspector, InspectorAudioSeekButtonId, instance);
        m_audioSourceList = MakeControl(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
            12, 366, 256, 112, m_inspector, 4121, instance);
        if (m_audioSourceList)
        {
            ListView_SetExtendedListViewStyle(m_audioSourceList, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
            LVCOLUMNW column{}; column.mask = LVCF_TEXT | LVCF_WIDTH;
            column.pszText = const_cast<wchar_t*>(L"Source"); column.cx = 92; ListView_InsertColumn(m_audioSourceList, 0, &column);
            column.pszText = const_cast<wchar_t*>(L"Clip"); column.cx = 92; ListView_InsertColumn(m_audioSourceList, 1, &column);
        }
        m_audioPlaybackStatus = MakeControl(0, L"STATIC", L"No source selected",
            WS_CHILD | WS_VISIBLE | SS_LEFT, 12, 482, 256, 30, m_inspector, 0, instance);
        m_audioPlayButton = MakeControl(0, L"BUTTON", L"Play",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 12, 514, 56, 26, m_inspector, InspectorAudioPlayId, instance);
        m_audioPauseButton = MakeControl(0, L"BUTTON", L"Pause",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 72, 514, 56, 26, m_inspector, InspectorAudioPauseId, instance);
        m_audioResumeButton = MakeControl(0, L"BUTTON", L"Resume",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 132, 514, 60, 26, m_inspector, InspectorAudioResumeId, instance);
        m_audioRestartButton = MakeControl(0, L"BUTTON", L"Restart",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 196, 514, 68, 26, m_inspector, InspectorAudioRestartId, instance);
        RefreshInspector(nullptr);

        return m_viewportPanel && m_videoPreviewPanel && m_videoPreviewTitle && m_videoPreviewStatus && m_sponsorPanel && m_sponsorTitle && m_sponsorLinks[0] && m_sponsorLinks[1] &&
            m_sponsorLinks[2] && m_promptPanel && m_promptTitle && m_promptEdit && m_promptApply &&
            m_promptClear && m_promptStatus && m_showcasePanel && m_gameCards[0] && m_gameCards[1] &&
            m_gameCards[2] && m_hierarchy && m_viewportPanel && m_viewportTitle && m_viewportStatus &&
            m_runtimePanel && m_runtimeTitle && m_runtimeStatus && m_runtimeStart && m_runtimeStop && m_graphExplorerButton && m_graphExplorerPanel.IsCreated() &&
            m_inspector && m_nameLabel && m_nameEdit && m_positionLabels[0] &&
            m_positionLabels[1] && m_positionLabels[2] && m_positionEdits[0] &&
            m_positionEdits[1] && m_positionEdits[2] && m_rotationLabels[0] && m_rotationLabels[1] && m_rotationLabels[2] &&
            m_rotationEdits[0] && m_rotationEdits[1] && m_rotationEdits[2] && m_scaleLabels[0] && m_scaleLabels[1] && m_scaleLabels[2] &&
            m_scaleEdits[0] && m_scaleEdits[1] && m_scaleEdits[2] && m_applyButton && m_audioStatus &&
            m_audioVolumeEdit && m_audioPitchEdit && m_audioLoopCheck && m_audioSpatialCheck &&
            m_audioBusCombo && m_audioApplyButton && m_audioPreviewButton && m_audioStopButton &&
            m_audioSeekEdit && m_audioSeekButton && m_audioSourceList && m_audioPlaybackStatus && m_audioPlayButton && m_audioPauseButton && m_audioResumeButton && m_audioRestartButton;
    }

    void EditorPanels::Layout(const RECT& client)
    {
        if (!m_hierarchy || !m_inspector) return;
        const int width = client.right - client.left;
        const int height = client.bottom - client.top;
        const auto& themeMetrics = ThemeManager::Instance().Metrics();
        const int margin = themeMetrics.margin;
        const int panelGap = themeMetrics.panelSpacing;
        const int controlHeight = themeMetrics.controlHeight;
        const int buttonHeight = themeMetrics.buttonHeight;
        const int sponsorH = themeMetrics.sponsorHeight;
        const int promptH = themeMetrics.promptHeight;
        const int showcaseH = themeMetrics.showcaseHeight;
        int hierarchyW = themeMetrics.hierarchyWidth;
        int runtimeW = themeMetrics.runtimeWidth;
        int inspectorW = themeMetrics.inspectorWidth;
        const int contentTop = sponsorH + promptH + showcaseH + margin * 3;
        const int contentH = (height - contentTop - margin * 2) > 160 ? height - contentTop - margin * 2 : 160;

        // Resolve the four primary editor columns through the same stable-ID
        // layout model used by persisted workspaces. Dock order is deterministic.
        LayoutWorkspace editorWorkspace;
        editorWorkspace.id = "editor.main";
        ThemeLayoutItem hierarchyLayout;
        hierarchyLayout.id = "editor.hierarchy";
        hierarchyLayout.dock = LayoutDock::Left;
        hierarchyLayout.bounds.width = hierarchyW + panelGap;
        hierarchyLayout.margins.right = panelGap;
        ThemeLayoutItem inspectorLayout;
        inspectorLayout.id = "editor.inspector";
        inspectorLayout.dock = LayoutDock::Right;
        inspectorLayout.bounds.width = inspectorW;
        ThemeLayoutItem runtimeLayout;
        runtimeLayout.id = "editor.runtime";
        runtimeLayout.dock = LayoutDock::Right;
        runtimeLayout.bounds.width = runtimeW + panelGap;
        runtimeLayout.margins.left = panelGap;
        ThemeLayoutItem viewportLayout;
        viewportLayout.id = "editor.viewport";
        viewportLayout.dock = LayoutDock::Fill;
        editorWorkspace.items = { hierarchyLayout, inspectorLayout, runtimeLayout, viewportLayout };
        const auto resolvedColumns = ResolveWorkspaceLayout(editorWorkspace, { 0, contentTop, width, contentH });
        if (resolvedColumns.size() != 4) return;
        hierarchyW = resolvedColumns[0].bounds.width;
        inspectorW = resolvedColumns[1].bounds.width;
        runtimeW = resolvedColumns[2].bounds.width;
        const int viewportX = resolvedColumns[3].bounds.x;
        const int viewportW = resolvedColumns[3].bounds.width;
        const int runtimeX = resolvedColumns[2].bounds.x;
        const int inspectorX = resolvedColumns[1].bounds.x;

        MoveWindow(m_sponsorPanel, 0, 0, width, sponsorH, TRUE);
        MoveWindow(m_sponsorTitle, margin, 10, 170, 22, TRUE);
        for (int i = 0; i < 3; ++i)
            MoveWindow(m_sponsorLinks[i], 200 + i * 210, 10, 195, 22, TRUE);

        const int promptTop = sponsorH + margin;
        MoveWindow(m_promptPanel, 0, promptTop, width, promptH, TRUE);
        MoveWindow(m_promptTitle, margin, promptTop + 8, width - margin * 2, 22, TRUE);
        MoveWindow(m_promptEdit, margin, promptTop + 34, width - 190, 70, TRUE);
        MoveWindow(m_promptApply, width - 170, promptTop + 34, 155, buttonHeight, TRUE);
        MoveWindow(m_promptClear, width - 170, promptTop + 70, 155, buttonHeight, TRUE);
        MoveWindow(m_promptStatus, margin, promptTop + 108, width - margin * 2, 22, TRUE);

        const int showcaseTop = promptTop + promptH + margin;
        MoveWindow(m_showcasePanel, 0, showcaseTop, width, showcaseH, TRUE);
        for (int i = 0; i < 3; ++i)
            MoveWindow(m_gameCards[i], margin + i * (width / 3), showcaseTop + 25, width / 3 - margin, 28, TRUE);

        const int contentX = 0;
        const int hierarchyHeight = (std::max)(120, contentH * 55 / 100);
        MoveWindow(m_hierarchy, contentX, contentTop, hierarchyW, hierarchyHeight, TRUE);
        const int assetTop = contentTop + hierarchyHeight + 4;
        MoveWindow(m_assetSearch, contentX, assetTop, hierarchyW - 4, controlHeight, TRUE);
        MoveWindow(m_assetTypeFilter, contentX, assetTop + 24, (hierarchyW - 4) / 2, 180, TRUE);
        MoveWindow(m_assetSort, contentX + (hierarchyW - 4) / 2 + 4, assetTop + 24, (hierarchyW - 4) / 2, 180, TRUE);
        const int assetButtonsTop = assetTop + 48;
        const int assetButtonWidth = (hierarchyW - 6) / 7;
        MoveWindow(m_assetImportButton, contentX, assetButtonsTop, assetButtonWidth, buttonHeight, TRUE);
        MoveWindow(m_assetRenameButton, contentX + assetButtonWidth, assetButtonsTop, assetButtonWidth, buttonHeight, TRUE);
        MoveWindow(m_assetCopyButton, contentX + assetButtonWidth * 2, assetButtonsTop, assetButtonWidth, buttonHeight, TRUE);
        MoveWindow(m_assetTrashButton, contentX + assetButtonWidth * 3, assetButtonsTop, assetButtonWidth, buttonHeight, TRUE);
        MoveWindow(m_assetRestoreButton, contentX + assetButtonWidth * 4, assetButtonsTop, assetButtonWidth, buttonHeight, TRUE);
        MoveWindow(m_assetMoveButton, contentX + assetButtonWidth * 5, assetButtonsTop, assetButtonWidth, buttonHeight, TRUE);
        MoveWindow(m_assetViewTrashButton, contentX + assetButtonWidth * 6, assetButtonsTop, hierarchyW - assetButtonWidth * 6, buttonHeight, TRUE);
        MoveWindow(m_assetStatus, contentX + 2, assetButtonsTop + 26, hierarchyW - 4, 32, TRUE);
        MoveWindow(m_assetBrowser, contentX, assetButtonsTop + 58, hierarchyW, contentH - hierarchyHeight - 110, TRUE);
        for(int i=0;i<ModelingToolCount;++i) MoveWindow(m_modelingTools[i],viewportX+i*78,contentTop,76,26,TRUE);
        const int viewportBodyHeight = (std::max)(120, contentH - 30);
        const int sceneHeight = (std::max)(80, viewportBodyHeight * 58 / 100);
        const int previewHeight = (std::max)(60, viewportBodyHeight - sceneHeight - 28);
        MoveWindow(m_viewportPanel, viewportX, contentTop + 30, viewportW, sceneHeight, TRUE);
        m_d3dViewport.Resize(viewportW, sceneHeight);
        MoveWindow(m_viewportTitle, viewportX + margin, contentTop + 34, viewportW - margin * 2, 24, TRUE);
        MoveWindow(m_viewportStatus, viewportX + margin, contentTop + 58, viewportW - margin * 4, 20, TRUE);
        const int previewTop = contentTop + 30 + sceneHeight + 4;
        MoveWindow(m_videoPreviewTitle, viewportX + margin, previewTop, viewportW - margin * 2, 24, TRUE);
        MoveWindow(m_videoPreviewPanel, viewportX, previewTop + 24, viewportW, previewHeight, TRUE);
        MoveWindow(m_videoPreviewStatus, viewportX + margin, previewTop + 26, viewportW - margin * 4, 18, TRUE);
        m_videoPreviewViewport.Resize(viewportW, previewHeight);
        MoveWindow(m_runtimePanel, runtimeX, contentTop, runtimeW, contentH, TRUE);
        MoveWindow(m_runtimeTitle, runtimeX + margin, contentTop + 12, runtimeW - margin * 2, 24, TRUE);
        MoveWindow(m_runtimeStatus, runtimeX + margin, contentTop + 48, runtimeW - margin * 2, 110, TRUE);
        MoveWindow(m_runtimeStart, runtimeX + margin, contentTop + 170, 95, 28, TRUE);
        MoveWindow(m_runtimeStop, runtimeX + margin + 100, contentTop + 170, 95, 28, TRUE);
        MoveWindow(m_graphExplorerButton, runtimeX + margin, contentTop + 208, runtimeW - margin * 2, 28, TRUE);

        MoveWindow(m_inspector, inspectorX, contentTop, inspectorW, contentH, TRUE);
        MoveWindow(m_nameLabel, 12, 12, 100, 22, TRUE);
        MoveWindow(m_nameEdit, 12, 36, inspectorW - 24, 25, TRUE);
        for (int i = 0; i < 3; ++i)
        {
            const int x = 12 + i * 84;
            MoveWindow(m_positionLabels[i], x, 64, 76, 20, TRUE);
            MoveWindow(m_positionEdits[i], x, 82, 76, 24, TRUE);
            MoveWindow(m_rotationLabels[i], x, 108, 76, 20, TRUE);
            MoveWindow(m_rotationEdits[i], x, 126, 76, 24, TRUE);
            MoveWindow(m_scaleLabels[i], x, 152, 76, 20, TRUE);
            MoveWindow(m_scaleEdits[i], x, 170, 76, 24, TRUE);
        }
        MoveWindow(m_applyButton, 12, 198, 145, 28, TRUE);
        MoveWindow(m_audioStatus, 12, 232, inspectorW - 24, 18, TRUE);
        MoveWindow(m_audioDisplayNameEdit, 12, 252, inspectorW - 24, 24, TRUE);
        MoveWindow(m_audioVolumeEdit, 70, 280, 70, 24, TRUE);
        MoveWindow(m_audioPitchEdit, 194, 280, 70, 24, TRUE);
        MoveWindow(m_audioLoopCheck, 12, 310, 78, 24, TRUE);
        MoveWindow(m_audioSpatialCheck, 94, 310, 92, 24, TRUE);
        MoveWindow(m_audioPlayOnAwakeCheck, 188, 310, inspectorW - 200, 24, TRUE);
        MoveWindow(m_audioMinDistanceEdit, 42, 336, 48, 24, TRUE);
        MoveWindow(m_audioMaxDistanceEdit, 126, 336, 48, 24, TRUE);
        MoveWindow(m_audioDopplerEdit, 228, 336, 42, 24, TRUE);
        MoveWindow(m_audioPriorityEdit, 62, 364, 48, 24, TRUE);
        MoveWindow(m_audioSpatialBlendEdit, 204, 392, 66, 24, TRUE);
        MoveWindow(m_audioBusCombo, 12, 420, inspectorW - 24, 180, TRUE);
        MoveWindow(m_audioApplyButton, 12, 448, 92, 26, TRUE);
        MoveWindow(m_audioPreviewButton, 112, 448, 72, 26, TRUE);
        MoveWindow(m_audioStopButton, 192, 448, 72, 26, TRUE);
        const int transportY = (std::max)(0, contentH - 26);
        MoveWindow(m_audioSeekEdit, 12, 478, 146, 24, TRUE);
        MoveWindow(m_audioSeekButton, 164, 478, inspectorW - 176, 24, TRUE);
        const int audioListHeight = (std::max)(24, transportY - 514 - 62);
        MoveWindow(m_audioSourceList, 12, 514, inspectorW - 24, audioListHeight, TRUE);
        MoveWindow(m_audioPlaybackStatus, 12, transportY - 30, inspectorW - 24, 26, TRUE);
        MoveWindow(m_audioPlayButton, 12, transportY, 56, 26, TRUE);
        MoveWindow(m_audioPauseButton, 72, transportY, 56, 26, TRUE);
        MoveWindow(m_audioResumeButton, 132, transportY, 60, 26, TRUE);
        MoveWindow(m_audioRestartButton, 196, transportY, 68, 26, TRUE);
    }

    void EditorPanels::AdvanceSponsorTicker(const int clientWidth) noexcept
    {
        if (clientWidth <= 0) return;
        const int cycleWidth = clientWidth + 620;
        m_sponsorOffset = (m_sponsorOffset + 1) % cycleWidth;
        for (int i = 0; i < 3; ++i)
        {
            int x = 200 + i * 210 - m_sponsorOffset;
            while (x < -200) x += cycleWidth;
            MoveWindow(m_sponsorLinks[i], x, 10, 195, 22, TRUE);
        }
    }

    void EditorPanels::RenderViewport(Scene::Scene* scene) noexcept
    {
        m_currentScene = scene;
        m_d3dViewport.Render(scene);
        m_videoPreviewViewport.Render(nullptr);
        RefreshAudioPlaybackState(scene);
    }

    void EditorPanels::Shutdown() noexcept
    {
        m_configurationAdapter.reset();
        m_graphExplorerPanel.Shutdown();
        (void)m_commandScheduler.CancelAll();
        m_scheduledCommandScene = nullptr;
        m_scheduledCommandSceneId.clear();
        m_scheduledCommandWorldId = 0;
        (void)m_audioPreview.Stop();
        m_undoHistory.clear();
        m_redoHistory.clear();
        m_historySceneId.clear();
        m_historyWorldId = 0;
        m_runtime = nullptr;
        m_currentScene = nullptr;
        m_d3dViewport.Destroy();
        m_videoPreviewViewport.Destroy();
    }

    void EditorPanels::RefreshHierarchy(const Scene::Scene* scene)
    {
        m_currentScene = const_cast<Scene::Scene*>(scene);
        if (!m_hierarchy) return;
        const auto selected = m_selectedEntity;
        m_refreshingHierarchy = true;
        TreeView_DeleteAllItems(m_hierarchy);
        if (!scene)
        {
            if (m_selectedWorldId != 0) (void)m_audioPreview.Stop();
            m_selectedEntity = 0; m_selectedWorldId = 0;
            m_refreshingHierarchy = false;
            RefreshInspector(nullptr);
            return;
        }
        if (selected)
        {
            const auto handle = scene->world.GetHandle(selected);
            if (handle)
            {
                if (m_selectedWorldId != 0 && m_selectedWorldId != handle.world)
                {
                    (void)m_audioPreview.Stop();
                    m_selectedAudioSourceIndex = 0;
                }
                m_selectedWorldId = handle.world;
            }
            else
            {
                (void)m_audioPreview.Stop();
                m_selectedEntity = 0;
                m_selectedWorldId = 0;
                m_selectedAudioSourceIndex = 0;
            }
        }
        const auto insertChildren = [&](auto&& self, Scene::EntityId parentId, HTREEITEM parentItem) -> void
        {
            for (const auto childId : scene->world.GetChildren(parentId))
            {
                const auto* entity = scene->world.FindEntity(childId);
                if (!entity) continue;
                std::wstring label = FromUtf8(entity->name);
                TVINSERTSTRUCTW item{};
                item.hParent = parentItem; item.hInsertAfter = TVI_LAST;
                item.item.mask = TVIF_TEXT | TVIF_PARAM; item.item.pszText = label.data();
                item.item.lParam = static_cast<LPARAM>(entity->id);
                const HTREEITEM inserted = TreeView_InsertItem(m_hierarchy, &item);
                if (entity->id == selected) TreeView_SelectItem(m_hierarchy, inserted);
                self(self, childId, inserted);
            }
        };
        for (const auto& entity : scene->world.GetEntities())
        {
            if (scene->world.GetParent(entity.id) != 0) continue;
            std::wstring label = FromUtf8(entity.name);
            TVINSERTSTRUCTW item{};
            item.hParent = TVI_ROOT; item.hInsertAfter = TVI_LAST;
            item.item.mask = TVIF_TEXT | TVIF_PARAM; item.item.pszText = label.data();
            item.item.lParam = static_cast<LPARAM>(entity.id);
            const HTREEITEM inserted = TreeView_InsertItem(m_hierarchy, &item);
            if (entity.id == selected) TreeView_SelectItem(m_hierarchy, inserted);
            insertChildren(insertChildren, entity.id, inserted);
        }
        if (selected && !scene->world.FindEntity(selected)) m_selectedEntity = 0;
        m_refreshingHierarchy = false;
        RefreshInspector(scene);
    }

    std::string EditorPanels::GetSelectedAudioSourceId() const
    {
        if (!m_currentScene || m_currentScene->world.GetWorldId() != m_selectedWorldId || !m_selectedEntity)
            return {};
        const auto* audio = m_currentScene->world.GetComponent<Scene::AudioSourceComponent>(m_selectedEntity);
        if (!audio || m_selectedAudioSourceIndex >= audio->sources.size()) return {};
        return audio->sources[m_selectedAudioSourceIndex].sourceId;
    }

    bool EditorPanels::SelectAudioSource(const Scene::Scene* scene, Scene::EntityId entity,
        const std::string& sourceId)
    {
        if (!scene || !entity || sourceId.empty() || m_runtime && m_runtime->IsPlaying()) return false;
        const auto* component = scene->world.GetComponent<Scene::AudioSourceComponent>(entity);
        if (!component) return false;
        const auto found = std::find_if(component->sources.begin(), component->sources.end(),
            [&](const Scene::AudioSourceSettings& source) { return source.sourceId == sourceId; });
        if (found == component->sources.end()) return false;
        if (m_selectedEntity != entity || m_selectedWorldId != scene->world.GetWorldId())
            (void)m_audioPreview.Stop();
        m_selectedEntity = entity;
        m_selectedWorldId = scene->world.GetWorldId();
        m_selectedAudioSourceIndex = static_cast<std::size_t>(std::distance(component->sources.begin(), found));
        RefreshHierarchy(scene);
        return true;
    }

    void EditorPanels::RefreshInspector(const Scene::Scene* scene)
    {
        ++m_selectionRevision;
        m_inspectorEditTarget = {};
        m_d3dViewport.SetSelectedEntity(m_selectedEntity);
        const auto* entity = scene ? scene->world.FindEntity(m_selectedEntity) : nullptr;
        if (!entity)
        {
            SetWindowTextW(m_nameEdit, L"");
            EnableWindow(m_nameEdit, FALSE);
            EnableWindow(m_applyButton, FALSE);
            for (int i = 0; i < 3; ++i)
            {
                SetWindowTextW(m_positionEdits[i], L"");
                SetWindowTextW(m_rotationEdits[i], L"");
                SetWindowTextW(m_scaleEdits[i], L"");
                EnableWindow(m_positionEdits[i], FALSE);
                EnableWindow(m_rotationEdits[i], FALSE);
                EnableWindow(m_scaleEdits[i], FALSE);
            }
            SetWindowTextW(m_audioStatus, L"Select an object to inspect its audio source.");
            if (m_audioSourceList) ListView_DeleteAllItems(m_audioSourceList);
            m_selectedAudioSourceIndex = 0;
            for (HWND control : {m_audioDisplayNameEdit, m_audioMinDistanceEdit, m_audioMaxDistanceEdit,
                m_audioDopplerEdit, m_audioPriorityEdit, m_audioSpatialBlendEdit, m_audioPlayOnAwakeCheck, m_audioVolumeEdit, m_audioPitchEdit,
                m_audioLoopCheck, m_audioSpatialCheck, m_audioBusCombo, m_audioApplyButton, m_audioPreviewButton,
                m_audioStopButton, m_audioSeekEdit, m_audioSeekButton, m_audioSourceList, m_audioPlayButton,
                m_audioPauseButton, m_audioResumeButton, m_audioRestartButton})
                if (control) EnableWindow(control, FALSE);
            SetWindowTextW(m_audioPlaybackStatus, L"No source selected");
            return;
        }
        m_inspectorEditTarget.entity = scene->world.GetHandle(m_selectedEntity);
        m_inspectorEditTarget.sceneId = scene->id;
        m_inspectorEditTarget.selectionRevision = m_selectionRevision;
        m_inspectorEditTarget.valid = static_cast<bool>(m_inspectorEditTarget.entity);
        SetWindowTextW(m_nameEdit, FromUtf8(entity->name).c_str());
        const BOOL canEditProperties = (m_runtime && m_runtime->IsPlaying()) ? FALSE : TRUE;
        EnableWindow(m_nameEdit, canEditProperties);
        if (const auto* transform = scene->world.GetComponent<Scene::TransformComponent>(m_selectedEntity))
        {
            EnableWindow(m_applyButton, canEditProperties);
            wchar_t value[48]{};
            for (int i = 0; i < 3; ++i)
            {
                swprintf_s(value, std::size(value), L"%.4f", transform->position[i]);
                SetWindowTextW(m_positionEdits[i], value);
                swprintf_s(value, std::size(value), L"%.4f", transform->rotation[i]);
                SetWindowTextW(m_rotationEdits[i], value);
                swprintf_s(value, std::size(value), L"%.4f", transform->scale[i]);
                SetWindowTextW(m_scaleEdits[i], value);
            }
        }
        else
        {
            EnableWindow(m_applyButton, FALSE);
            for (int i = 0; i < 3; ++i)
            {
                SetWindowTextW(m_positionEdits[i], L"");
                SetWindowTextW(m_rotationEdits[i], L"");
                SetWindowTextW(m_scaleEdits[i], L"");
                EnableWindow(m_positionEdits[i], FALSE);
                EnableWindow(m_rotationEdits[i], FALSE);
                EnableWindow(m_scaleEdits[i], FALSE);
            }
        }
        if (scene->world.GetComponent<Scene::TransformComponent>(m_selectedEntity))
            for (int i = 0; i < 3; ++i)
            {
                EnableWindow(m_positionEdits[i], canEditProperties);
                EnableWindow(m_rotationEdits[i], canEditProperties);
                EnableWindow(m_scaleEdits[i], canEditProperties);
            }
        const auto* audio = scene->world.GetComponent<Scene::AudioSourceComponent>(m_selectedEntity);
        if (!audio || audio->sources.empty())
        {
            SetWindowTextW(m_audioStatus, L"No Audio Source - use right-click > Audio to assign a clip");
            if (m_audioSourceList) ListView_DeleteAllItems(m_audioSourceList);
            m_selectedAudioSourceIndex = 0;
            for (HWND control : {m_audioDisplayNameEdit, m_audioMinDistanceEdit, m_audioMaxDistanceEdit,
                m_audioDopplerEdit, m_audioPriorityEdit, m_audioPlayOnAwakeCheck, m_audioVolumeEdit, m_audioPitchEdit,
                m_audioLoopCheck, m_audioSpatialCheck, m_audioBusCombo, m_audioApplyButton, m_audioPreviewButton,
                m_audioStopButton, m_audioSeekEdit, m_audioSeekButton, m_audioSourceList, m_audioPlayButton,
                m_audioPauseButton, m_audioResumeButton, m_audioRestartButton})
                if (control) EnableWindow(control, FALSE);
            SetWindowTextW(m_audioPlaybackStatus, L"No audio sources on selected object");
            return;
        }

        m_selectedAudioSourceIndex = (std::min)(m_selectedAudioSourceIndex, audio->sources.size() - 1);
        if (m_audioSourceList)
        {
            m_refreshingAudioSourceList = true;
            ListView_DeleteAllItems(m_audioSourceList);
            for (std::size_t index = 0; index < audio->sources.size(); ++index)
            {
                const auto& itemSource = audio->sources[index];
                std::wstring clipName = FromUtf8(itemSource.assetGuid);
                for (const auto& asset : m_assetRecords)
                    if (asset.id == itemSource.assetGuid) { clipName = asset.relativePath.filename().wstring(); break; }
                std::wstring sourceName = !itemSource.displayName.empty() ? FromUtf8(itemSource.displayName) :
                    (itemSource.sourceId.empty() ? L"(unnamed source " + std::to_wstring(index + 1) + L")" : FromUtf8(itemSource.sourceId));
                LVITEMW item{};
                item.mask = LVIF_TEXT | LVIF_PARAM;
                item.iItem = static_cast<int>(index);
                item.pszText = sourceName.data();
                item.lParam = static_cast<LPARAM>(index);
                const int row = ListView_InsertItem(m_audioSourceList, &item);
                if (row >= 0) SetListViewItemTextW(m_audioSourceList, row, 1, clipName.data());
            }
            ListView_SetItemState(m_audioSourceList, static_cast<int>(m_selectedAudioSourceIndex),
                LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            EnableWindow(m_audioSourceList, TRUE);
            m_refreshingAudioSourceList = false;
        }

        const auto& source = audio->sources[m_selectedAudioSourceIndex];
        m_inspectorEditTarget.audioSourceId = source.sourceId;
        std::wstring assetName = FromUtf8(source.assetGuid);
        for (const auto& asset : m_assetRecords)
            if (asset.id == source.assetGuid) { assetName = asset.relativePath.filename().wstring(); break; }
        const std::wstring status = L"Audio Source: " + assetName + L"  (" +
            std::to_wstring(audio->sources.size()) + L" source(s))";
        SetWindowTextW(m_audioStatus, status.c_str());
        wchar_t value[48]{};
        swprintf_s(value, std::size(value), L"%.3f", source.volume); SetWindowTextW(m_audioVolumeEdit, value);
        swprintf_s(value, std::size(value), L"%.3f", source.pitch); SetWindowTextW(m_audioPitchEdit, value);
        SetWindowTextW(m_audioDisplayNameEdit, FromUtf8(source.displayName).c_str());
        swprintf_s(value, std::size(value), L"%.3f", source.minDistance); SetWindowTextW(m_audioMinDistanceEdit, value);
        swprintf_s(value, std::size(value), L"%.3f", source.maxDistance); SetWindowTextW(m_audioMaxDistanceEdit, value);
        swprintf_s(value, std::size(value), L"%.3f", source.dopplerFactor); SetWindowTextW(m_audioDopplerEdit, value);
        swprintf_s(value, std::size(value), L"%.3f", source.priority); SetWindowTextW(m_audioPriorityEdit, value);
        swprintf_s(value, std::size(value), L"%.3f", source.spatialBlend); SetWindowTextW(m_audioSpatialBlendEdit, value);
        CheckDlgButton(m_inspector, InspectorAudioPlayOnAwakeId, source.playOnAwake ? BST_CHECKED : BST_UNCHECKED);
        if (m_audioBusCombo)
        {
            SendMessageW(m_audioBusCombo, CB_RESETCONTENT, 0, 0);
            std::vector<std::string> busNames{"Master"};
            if (m_runtime && m_runtime->Audio().IsInitialized()) busNames = m_runtime->Audio().GetBusNames();
            for (const auto& bus : busNames)
            {
                const std::wstring wide = FromUtf8(bus);
                SendMessageW(m_audioBusCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide.c_str()));
            }
            const std::wstring selectedBus = FromUtf8(source.bus.empty() ? "Master" : source.bus);
            const LRESULT busIndex = SendMessageW(m_audioBusCombo, CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1),
                reinterpret_cast<LPARAM>(selectedBus.c_str()));
            if (busIndex != CB_ERR) SendMessageW(m_audioBusCombo, CB_SETCURSEL, busIndex, 0);
            else
            {
                const LRESULT added = SendMessageW(m_audioBusCombo, CB_ADDSTRING, 0,
                    reinterpret_cast<LPARAM>(selectedBus.c_str()));
                if (added != CB_ERR && added != CB_ERRSPACE)
                    SendMessageW(m_audioBusCombo, CB_SETCURSEL, added, 0);
            }
        }
        CheckDlgButton(m_inspector, InspectorAudioLoopId, source.looping ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(m_inspector, InspectorAudioSpatialId, source.spatialBlend > 0.0f ? BST_CHECKED : BST_UNCHECKED);
        for (HWND control : {m_audioDisplayNameEdit, m_audioMinDistanceEdit, m_audioMaxDistanceEdit,
            m_audioDopplerEdit, m_audioPriorityEdit, m_audioSpatialBlendEdit, m_audioPlayOnAwakeCheck, m_audioVolumeEdit,
            m_audioPitchEdit, m_audioLoopCheck, m_audioSpatialCheck, m_audioBusCombo, m_audioApplyButton})
            if (control) EnableWindow(control, canEditProperties);
        const BOOL hasClip = (!source.assetGuid.empty() && HasUniqueAudioSourceId(*audio, m_selectedAudioSourceIndex)) ? TRUE : FALSE;
        for (HWND control : {m_audioPreviewButton, m_audioStopButton, m_audioPlayButton,
            m_audioPauseButton, m_audioResumeButton, m_audioRestartButton})
            if (control) EnableWindow(control, hasClip);
        RefreshAudioPlaybackState(scene);
    }

    bool EditorPanels::PreviewSelectedAudio(const Scene::Scene* scene)
    {
        const auto* component = scene ? scene->world.GetComponent<Scene::AudioSourceComponent>(m_selectedEntity) : nullptr;
        if (!m_runtime || !component || m_selectedAudioSourceIndex >= component->sources.size()) return false;
        const auto& source = component->sources[m_selectedAudioSourceIndex];
        if (!HasUniqueAudioSourceId(*component, m_selectedAudioSourceIndex)) return false;
        if (m_runtime->IsPlaying())
            return m_runtime->ControlRuntimeAudioSource(m_selectedEntity, source.sourceId,
                Runtime::RuntimeAudioTransportCommand::Play);
        const std::string key = AudioSourcePreviewKey(scene->world, m_selectedEntity, source.sourceId);
        if (key.empty()) return false;
        Runtime::RuntimeAudioPlaybackState playback{};
        if (m_audioPreview.GetSourcePlaybackState(key, playback))
            return m_audioPreview.ControlSource(key, Runtime::RuntimeAudioTransportCommand::Play);
        Audio::AudioPlaybackOptions options{};
        options.bus = source.bus; options.volume = source.volume; options.pitch = source.pitch;
        options.looping = source.looping; options.stream = source.stream; options.spatialized = source.spatialized;
        options.spatialBlend = source.spatialBlend;
        options.position = source.localPosition;
        if (source.spatialBlend > 0.0f)
        {
            Transform::WorldTransform transform{};
            Transform::TransformSystem transforms(scene->world);
            if (transforms.GetWorld(m_selectedEntity, transform))
            {
                const auto& m = transform.matrix; const auto& p = source.localPosition;
                options.position = {
                    m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3],
                    m[4] * p[0] + m[5] * p[1] + m[6] * p[2] + m[7],
                    m[8] * p[0] + m[9] * p[1] + m[10] * p[2] + m[11]};
            }
        }
        options.minDistance = source.minDistance; options.maxDistance = source.maxDistance;
        options.dopplerFactor = source.dopplerFactor; options.priority = source.priority;
        return m_audioPreview.StartSource(*m_runtime, key, source.assetGuid, options);
    }

    bool EditorPanels::ControlSelectedAudio(const Scene::Scene* scene,
        Runtime::RuntimeAudioTransportCommand command)
    {
        const auto* component = scene ? scene->world.GetComponent<Scene::AudioSourceComponent>(m_selectedEntity) : nullptr;
        if (!m_runtime || !component || m_selectedAudioSourceIndex >= component->sources.size()) return false;
        const auto& source = component->sources[m_selectedAudioSourceIndex];
        if (!HasUniqueAudioSourceId(*component, m_selectedAudioSourceIndex)) return false;
        if (command == Runtime::RuntimeAudioTransportCommand::Play)
            return PreviewSelectedAudio(scene);
        if (m_runtime->IsPlaying())
            return m_runtime->ControlRuntimeAudioSource(m_selectedEntity, source.sourceId, command);
        const std::string key = AudioSourcePreviewKey(scene->world, m_selectedEntity, source.sourceId);
        return !key.empty() && m_audioPreview.ControlSource(key, command);
    }

    bool EditorPanels::SeekSelectedAudio(const Scene::Scene* scene, const std::uint64_t frame)
    {
        const auto* component = scene ? scene->world.GetComponent<Scene::AudioSourceComponent>(m_selectedEntity) : nullptr;
        if (!component || m_selectedAudioSourceIndex >= component->sources.size() || !m_runtime) return false;
        const auto& source = component->sources[m_selectedAudioSourceIndex];
        if (!HasUniqueAudioSourceId(*component, m_selectedAudioSourceIndex)) return false;
        if (m_runtime->IsPlaying())
            return m_runtime->SeekRuntimeAudioSource(m_selectedEntity, source.sourceId, frame);
        const std::string key = AudioSourcePreviewKey(scene->world, m_selectedEntity, source.sourceId);
        return !key.empty() && m_audioPreview.SeekSource(key, frame);
    }

    void EditorPanels::RefreshAudioPlaybackState(const Scene::Scene* scene)
    {
        const auto* component = scene ? scene->world.GetComponent<Scene::AudioSourceComponent>(m_selectedEntity) : nullptr;
        if (!component || m_selectedAudioSourceIndex >= component->sources.size())
        {
            SetWindowTextW(m_audioPlaybackStatus, L"No source selected");
            return;
        }
        if (m_runtime && !m_runtime->IsPlaying())
        {
            for (const auto& source : component->sources)
            {
                if (!source.spatialized) continue;
                const std::string key = AudioSourcePreviewKey(scene->world, m_selectedEntity, source.sourceId);
                if (key.empty()) continue;
                std::array<float, 3> position = source.localPosition;
                std::array<float, 3> direction{0.0f, 0.0f, -1.0f};
                Transform::WorldTransform transform{};
                Transform::TransformSystem transforms(scene->world);
                if (transforms.GetWorld(m_selectedEntity, transform))
                {
                    const auto& m = transform.matrix;
                    const auto& p = source.localPosition;
                    position = {
                        m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3],
                        m[4] * p[0] + m[5] * p[1] + m[6] * p[2] + m[7],
                        m[8] * p[0] + m[9] * p[1] + m[10] * p[2] + m[11]};
                    direction = {-m[2], -m[6], -m[10]};
                    const float lengthSquared = direction[0]*direction[0] +
                        direction[1]*direction[1] + direction[2]*direction[2];
                    if (std::isfinite(lengthSquared) && lengthSquared > 1.0e-12f)
                    {
                        const float inverseLength = 1.0f / std::sqrt(lengthSquared);
                        for (float& value : direction) value *= inverseLength;
                    }
                    else direction = {0.0f, 0.0f, -1.0f};
                }
                (void)m_audioPreview.SetSourceSpatial(key, position, direction, {0.0f, 0.0f, 0.0f});
            }
        }
        const auto& source = component->sources[m_selectedAudioSourceIndex];
        Runtime::RuntimeAudioPlaybackState state{};
        bool found = false;
        if (m_runtime && m_runtime->IsPlaying())
            found = m_runtime->GetRuntimeAudioSourcePlaybackState(m_selectedEntity, source.sourceId, state);
        else
            found = m_audioPreview.GetSourcePlaybackState(AudioSourcePreviewKey(scene->world, m_selectedEntity, source.sourceId), state);
        if (!found)
        {
            SetWindowTextW(m_audioPlaybackStatus, L"STOPPED / NOT INITIALIZED");
            return;
        }
        const wchar_t* label = state.failed ? L"FAILED" : !state.valid ? L"NOT LOADED" :
            state.playing ? L"PLAYING" : state.paused ? L"PAUSED" : L"STOPPED";
        const std::wstring text = std::wstring(label) + L"  " +
            std::to_wstring(state.cursorFrames) + L" / " + std::to_wstring(state.lengthFrames) + L" frames";
        SetWindowTextW(m_audioPlaybackStatus, text.c_str());
        if (m_audioSeekEdit)
            SetWindowTextW(m_audioSeekEdit, std::to_wstring(state.cursorFrames).c_str());
    }

    void EditorPanels::SetProjectAssetContext(const std::filesystem::path& projectRoot,
        const std::filesystem::path& assetDirectory, Project::AssetRegistry* registry) noexcept
    {
        m_projectRoot = projectRoot;
        m_assetDirectory = assetDirectory;
        m_assetRegistry = registry;
        m_mediaLibrary.reset();
        m_lastTrashedAssetId.clear();
        m_showingTrash = false;
        m_trashRecords.clear();
        if (m_assetViewTrashButton) SetWindowTextW(m_assetViewTrashButton, L"View Trash");
        if (m_assetRegistry && !m_projectRoot.empty() && !m_assetDirectory.empty())
        {
            try { m_mediaLibrary = std::make_unique<Project::MediaLibraryService>(m_projectRoot, m_assetDirectory, *m_assetRegistry); }
            catch (...) { m_mediaLibrary.reset(); }
        }
        const bool connected = m_mediaLibrary != nullptr;
        for (HWND control : {m_assetImportButton, m_assetRenameButton, m_assetCopyButton, m_assetTrashButton, m_assetMoveButton})
            if (control) EnableWindow(control, connected ? TRUE : FALSE);
        if (m_assetRestoreButton) EnableWindow(m_assetRestoreButton, FALSE);
        if (m_assetViewTrashButton) EnableWindow(m_assetViewTrashButton, connected ? TRUE : FALSE);
        if (m_assetStatus) SetWindowTextW(m_assetStatus, connected ? L"Ready — select assets for file operations." : L"Open a project to use the media library.");
    }

    void EditorPanels::SetAssetCatalog(const std::vector<Project::AssetRecord>& assets)
    {
        m_assetRecords = assets;
        m_trashRecords.clear();
        if (m_showingTrash && m_mediaLibrary) {
            std::string trashError;
            m_trashRecords = m_mediaLibrary->ListTrash(trashError);
            m_assetRecords.clear();
            for (const auto& trash : m_trashRecords)
                m_assetRecords.push_back({trash.assetId, trash.originalRelativePath, Project::AssetType::Unknown, trash.sizeBytes, 0, {}});
            if (m_assetStatus) SetWindowTextW(m_assetStatus, trashError.empty() ? L"Persistent project trash — select entries and Restore." : (L"Trash listing failed: " + FromUtf8(trashError)).c_str());
        } else if (m_assetRegistry) {
            Project::AssetQuery query{};
            if (m_assetSearch) { wchar_t searchText[512]{}; GetWindowTextW(m_assetSearch, searchText, static_cast<int>(std::size(searchText))); query.searchText = ToUtf8(searchText); }
            const int typeIndex = m_assetTypeFilter ? static_cast<int>(SendMessageW(m_assetTypeFilter, CB_GETCURSEL, 0, 0)) : 0;
            if (typeIndex > 0 && typeIndex <= 7) query.type = static_cast<Project::AssetType>(typeIndex);
            const int sortIndex = m_assetSort ? static_cast<int>(SendMessageW(m_assetSort, CB_GETCURSEL, 0, 0)) : 0;
            query.sortBy = static_cast<Project::AssetSortField>(sortIndex >= 0 ? sortIndex % 5 : 0);
            query.descending = sortIndex >= 5;
            m_assetRecords = m_assetRegistry->QueryAssets(query);
        }
        if (!m_assetBrowser) return;
        ListView_DeleteAllItems(m_assetBrowser);
        for (std::size_t index = 0; index < m_assetRecords.size(); ++index)
        {
            const auto& asset = m_assetRecords[index];
            const std::wstring name = asset.relativePath.filename().wstring();
            LVITEMW item{};
            item.mask = LVIF_TEXT | LVIF_PARAM;
            item.iItem = static_cast<int>(index);
            item.pszText = const_cast<wchar_t*>(name.c_str());
            item.lParam = static_cast<LPARAM>(index);
            const int row = ListView_InsertItem(m_assetBrowser, &item);
            if (row >= 0)
            {
                ListView_SetItemTextW(m_assetBrowser, row, 1, const_cast<wchar_t*>(m_showingTrash ? L"Trash" : AssetTypeName(asset.type)));
                const std::wstring size = std::to_wstring(asset.sizeBytes);
                ListView_SetItemTextW(m_assetBrowser, row, 2, const_cast<wchar_t*>(size.c_str()));
                std::wstring duration = L"—";
                if (asset.metadata.duration100ns)
                {
                    const auto seconds = asset.metadata.duration100ns / 10000000ULL;
                    duration = std::to_wstring(seconds / 60) + L":" +
                        (seconds % 60 < 10 ? L"0" : L"") + std::to_wstring(seconds % 60);
                }
                ListView_SetItemTextW(m_assetBrowser, row, 3, const_cast<wchar_t*>(duration.c_str()));
                std::wstring dimensions = L"—";
                if (asset.metadata.width && asset.metadata.height)
                    dimensions = std::to_wstring(asset.metadata.width) + L"x" + std::to_wstring(asset.metadata.height);
                ListView_SetItemTextW(m_assetBrowser, row, 4, const_cast<wchar_t*>(dimensions.c_str()));
            }
        }
    }

    void EditorPanels::RecordUndo(Scene::Scene& scene, UndoCommand command)
    {
        if (!command.undo || !command.redo) return;
        if (m_historySceneId != scene.id || m_historyWorldId != scene.world.GetWorldId())
        {
            m_undoHistory.clear();
            m_redoHistory.clear();
            m_historySceneId = scene.id;
            m_historyWorldId = scene.world.GetWorldId();
        }
        m_undoHistory.push_back(std::move(command));
        constexpr std::size_t maximumHistory = 64;
        if (m_undoHistory.size() > maximumHistory) m_undoHistory.erase(m_undoHistory.begin());
        m_redoHistory.clear();
    }

    bool EditorPanels::Undo(Scene::Scene* scene)
    {
        if (!scene || (m_runtime && m_runtime->IsPlaying()) || m_undoHistory.empty()) return false;
        if (m_historySceneId != scene->id || m_historyWorldId != scene->world.GetWorldId())
        {
            m_undoHistory.clear(); m_redoHistory.clear();
            m_historySceneId = scene->id; m_historyWorldId = scene->world.GetWorldId();
            return false;
        }
        UndoCommand command = std::move(m_undoHistory.back());
        m_undoHistory.pop_back();
        (void)m_audioPreview.Stop();
        if (!command.undo(*scene))
        {
            m_undoHistory.push_back(std::move(command));
            return false;
        }
        scene->dirty = true;
        m_redoHistory.push_back(std::move(command));
        RefreshHierarchy(scene);
        SetWindowTextW(m_promptStatus, (L"Undo: " + m_redoHistory.back().label).c_str());
        return true;
    }

    bool EditorPanels::Redo(Scene::Scene* scene)
    {
        if (!scene || (m_runtime && m_runtime->IsPlaying()) || m_redoHistory.empty()) return false;
        if (m_historySceneId != scene->id || m_historyWorldId != scene->world.GetWorldId())
        {
            m_undoHistory.clear(); m_redoHistory.clear();
            m_historySceneId = scene->id; m_historyWorldId = scene->world.GetWorldId();
            return false;
        }
        UndoCommand command = std::move(m_redoHistory.back());
        m_redoHistory.pop_back();
        (void)m_audioPreview.Stop();
        if (!command.redo(*scene))
        {
            m_redoHistory.push_back(std::move(command));
            return false;
        }
        scene->dirty = true;
        m_undoHistory.push_back(std::move(command));
        RefreshHierarchy(scene);
        SetWindowTextW(m_promptStatus, (L"Redo: " + m_undoHistory.back().label).c_str());
        return true;
    }

    void EditorPanels::ShowObjectContextMenu(Scene::Scene* scene, Scene::EntityId entityId, POINT cursor)
    {
        if (!scene || !scene->world.FindEntity(entityId)) return;
        if (m_selectedEntity != entityId)
        {
            (void)m_audioPreview.Stop();
            m_selectedAudioSourceIndex = 0;
        }
        m_selectedEntity = entityId;
        RefreshHierarchy(scene);
        const auto* entity = scene->world.FindEntity(entityId);
        if (!entity) return;

        HMENU menu = CreatePopupMenu();
        HMENU transformMenu = CreatePopupMenu();
        HMENU audioMenu = CreatePopupMenu();
        HMENU assetMenu = CreatePopupMenu();
        if (!menu || !transformMenu || !audioMenu || !assetMenu)
        {
            if (menu) DestroyMenu(menu);
            if (transformMenu) DestroyMenu(transformMenu);
            if (audioMenu) DestroyMenu(audioMenu);
            if (assetMenu) DestroyMenu(assetMenu);
            return;
        }
        AppendMenuW(menu, MF_STRING, ContextSelectId, L"Select Object");
        AppendMenuW(menu, MF_STRING, ContextRenameId, L"Rename");
        AppendMenuW(menu, MF_STRING, ContextDuplicateId, L"Duplicate");
        AppendMenuW(menu, MF_STRING, ContextDeleteId, L"Delete");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(transformMenu, MF_STRING, ContextResetPositionId, L"Reset Position");
        AppendMenuW(transformMenu, MF_STRING, ContextResetRotationId, L"Reset Rotation");
        AppendMenuW(transformMenu, MF_STRING, ContextResetScaleId, L"Reset Scale");
        AppendMenuW(transformMenu, MF_STRING, ContextResetTransformId, L"Reset Transform");
        AppendMenuW(transformMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(transformMenu, MF_STRING, ContextCopyTransformId, L"Copy Transform");
        AppendMenuW(transformMenu, MF_STRING | (m_transformClipboard ? 0 : MF_GRAYED), ContextPasteTransformId, L"Paste Transform");
        AppendMenuW(transformMenu, MF_STRING, ContextCopyPositionId, L"Copy Position");
        AppendMenuW(transformMenu, MF_STRING | (m_transformClipboard ? 0 : MF_GRAYED), ContextPastePositionId, L"Paste Position");
        AppendMenuW(transformMenu, MF_STRING, ContextCopyRotationId, L"Copy Rotation");
        AppendMenuW(transformMenu, MF_STRING | (m_transformClipboard ? 0 : MF_GRAYED), ContextPasteRotationId, L"Paste Rotation");
        AppendMenuW(transformMenu, MF_STRING, ContextCopyScaleId, L"Copy Scale");
        AppendMenuW(transformMenu, MF_STRING | (m_transformClipboard ? 0 : MF_GRAYED), ContextPasteScaleId, L"Paste Scale");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(transformMenu), L"Transform");
        AppendMenuW(menu, MF_STRING, ContextCreateChildId, L"Create Child Object");
        if (scene->world.GetParent(entityId) != 0)
            AppendMenuW(menu, MF_STRING, ContextDetachParentId, L"Detach From Parent");
        AppendMenuW(menu, MF_STRING, ContextToggleEnabledId, entity->enabled ? L"Disable Object" : L"Enable Object");

        m_contextAudioAssetGuids.clear();
        for (const auto& asset : m_assetRecords)
        {
            if (asset.type != Project::AssetType::Audio || m_contextAudioAssetGuids.size() >= 300) continue;
            const UINT id = ContextAudioAssetBaseId + static_cast<UINT>(m_contextAudioAssetGuids.size());
            m_contextAudioAssetGuids.push_back(asset.id);
            const std::wstring label = asset.relativePath.filename().wstring();
            AppendMenuW(assetMenu, MF_STRING, id, label.c_str());
        }
        if (m_contextAudioAssetGuids.empty())
            AppendMenuW(assetMenu, MF_STRING | MF_GRAYED, 0, L"No imported audio assets");
        AppendMenuW(audioMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(assetMenu), L"Assign / Replace Audio Clip");
        AppendMenuW(audioMenu, MF_STRING, ContextAddAudioSourceId, L"Add Audio Source");
        AppendMenuW(audioMenu, MF_STRING, ContextRemoveAudioId, L"Remove Selected Source");
        AppendMenuW(audioMenu, MF_STRING, ContextPreviewAudioId, L"Play Selected Source");
        AppendMenuW(audioMenu, MF_STRING, ContextStopPreviewId, L"Stop Selected Source");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(audioMenu), L"Audio");

        const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
            cursor.x, cursor.y, 0, m_parent, nullptr);
        DestroyMenu(menu);
        if (command) (void)HandleCommand(MAKEWPARAM(command, 0), 0, scene, nullptr);
    }

    std::optional<std::string> EditorPanels::TakeTimelineDragAsset() noexcept
    {
        auto result = std::move(m_timelineDragAsset);
        m_timelineDragAsset.reset();
        return result;
    }

    bool EditorPanels::HandleNotify(const NMHDR* notification, Scene::Scene* scene)
    {
        if (m_runtime && m_runtime->IsPlaying())
        {
            const bool audioSourceSelection = notification && notification->hwndFrom == m_audioSourceList &&
                notification->code == LVN_ITEMCHANGED;
            const bool hierarchySelection = notification && notification->hwndFrom == m_hierarchy &&
                notification->code == TVN_SELCHANGEDW;
            if (!audioSourceSelection && !hierarchySelection) return false;
        }
        if (notification && notification->hwndFrom == m_assetBrowser && notification->code == LVN_BEGINDRAG)
        {
            const auto* drag = reinterpret_cast<const NMLISTVIEW*>(notification);
            if (m_showingTrash || !m_assetRegistry || drag->iItem < 0 ||
                static_cast<std::size_t>(drag->iItem) >= m_assetRecords.size()) return true;
            const auto& asset = m_assetRecords[static_cast<std::size_t>(drag->iItem)];
            if (asset.id.empty() || (asset.type != Project::AssetType::Audio &&
                asset.type != Project::AssetType::Video))
            {
                if (m_assetStatus) SetWindowTextW(m_assetStatus,
                    L"Only registered audio and video assets can be dropped onto Timeline tracks.");
                return true;
            }
            m_timelineDragAsset = asset.id;
            return true;
        }
        if (notification && notification->hwndFrom == m_hierarchy && notification->code == NM_RCLICK && scene)
        {
            POINT cursor{}; GetCursorPos(&cursor);
            POINT local = cursor; ScreenToClient(m_hierarchy, &local);
            TVHITTESTINFO hit{}; hit.pt = local;
            const HTREEITEM item = TreeView_HitTest(m_hierarchy, &hit);
            if (!item) return true;
            TVITEMW value{}; value.mask = TVIF_PARAM; value.hItem = item;
            if (!TreeView_GetItem(m_hierarchy, &value)) return true;
            if (m_selectedEntity != static_cast<Scene::EntityId>(value.lParam)) { (void)m_audioPreview.Stop(); m_selectedAudioSourceIndex = 0; }
            m_selectedEntity = static_cast<Scene::EntityId>(value.lParam);
            TreeView_SelectItem(m_hierarchy, item);
            const auto* entity = scene->world.FindEntity(m_selectedEntity);
            if (!entity) return true;

            HMENU menu = CreatePopupMenu();
            HMENU transformMenu = CreatePopupMenu();
            HMENU audioMenu = CreatePopupMenu();
            HMENU assetMenu = CreatePopupMenu();
            if (!menu || !transformMenu || !audioMenu || !assetMenu)
            {
                if (menu) DestroyMenu(menu);
                if (transformMenu) DestroyMenu(transformMenu);
                if (audioMenu) DestroyMenu(audioMenu);
                if (assetMenu) DestroyMenu(assetMenu);
                return true;
            }
            AppendMenuW(menu, MF_STRING, ContextSelectId, L"Select Object");
            AppendMenuW(menu, MF_STRING, ContextRenameId, L"Rename");
            AppendMenuW(menu, MF_STRING, ContextDuplicateId, L"Duplicate");
            AppendMenuW(menu, MF_STRING, ContextDeleteId, L"Delete");
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(transformMenu, MF_STRING, ContextResetPositionId, L"Reset Position");
            AppendMenuW(transformMenu, MF_STRING, ContextResetRotationId, L"Reset Rotation");
            AppendMenuW(transformMenu, MF_STRING, ContextResetScaleId, L"Reset Scale");
            AppendMenuW(transformMenu, MF_STRING, ContextResetTransformId, L"Reset Transform");
            AppendMenuW(transformMenu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(transformMenu, MF_STRING, ContextCopyTransformId, L"Copy Transform");
            AppendMenuW(transformMenu, MF_STRING, ContextPasteTransformId, L"Paste Transform");
            AppendMenuW(transformMenu, MF_STRING, ContextCopyPositionId, L"Copy Position");
            AppendMenuW(transformMenu, MF_STRING, ContextPastePositionId, L"Paste Position");
            AppendMenuW(transformMenu, MF_STRING, ContextCopyRotationId, L"Copy Rotation");
            AppendMenuW(transformMenu, MF_STRING, ContextPasteRotationId, L"Paste Rotation");
            AppendMenuW(transformMenu, MF_STRING, ContextCopyScaleId, L"Copy Scale");
            AppendMenuW(transformMenu, MF_STRING, ContextPasteScaleId, L"Paste Scale");
            AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(transformMenu), L"Transform");
            AppendMenuW(menu, MF_STRING, ContextCreateChildId, L"Create Child Object");
            if (scene->world.GetParent(m_selectedEntity) != 0)
                AppendMenuW(menu, MF_STRING, ContextDetachParentId, L"Detach From Parent");
            AppendMenuW(menu, MF_STRING, ContextToggleEnabledId, entity->enabled ? L"Disable Object" : L"Enable Object");

            m_contextAudioAssetGuids.clear();
            for (const auto& asset : m_assetRecords)
            {
                if (asset.type != Project::AssetType::Audio || m_contextAudioAssetGuids.size() >= 300) continue;
                const UINT id = ContextAudioAssetBaseId + static_cast<UINT>(m_contextAudioAssetGuids.size());
                m_contextAudioAssetGuids.push_back(asset.id);
                const std::wstring label = asset.relativePath.filename().wstring();
                AppendMenuW(assetMenu, MF_STRING, id, label.c_str());
            }
            if (m_contextAudioAssetGuids.empty())
                AppendMenuW(assetMenu, MF_STRING | MF_GRAYED, 0, L"No imported audio assets");
            AppendMenuW(audioMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(assetMenu), L"Assign / Replace Audio Clip");
            AppendMenuW(audioMenu, MF_STRING, ContextAddAudioSourceId, L"Add Audio Source");
            AppendMenuW(audioMenu, MF_STRING, ContextRemoveAudioId, L"Remove Selected Source");
            AppendMenuW(audioMenu, MF_STRING, ContextPreviewAudioId, L"Play Selected Source");
            AppendMenuW(audioMenu, MF_STRING, ContextStopPreviewId, L"Stop Selected Source");
            AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(audioMenu), L"Audio");

            const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                cursor.x, cursor.y, 0, m_parent, nullptr);
            DestroyMenu(menu);
            if (command) (void)HandleCommand(MAKEWPARAM(command, 0), 0, scene, nullptr);
            return true;
        }
        if (notification && notification->hwndFrom == m_hierarchy && notification->code == TVN_ENDLABELEDITW && scene)
        {
            const auto* edit = reinterpret_cast<const NMTVDISPINFOW*>(notification);
            TVITEMW renamedItem{};
            renamedItem.mask = TVIF_PARAM;
            renamedItem.hItem = edit->item.hItem;
            const bool hasItem = TreeView_GetItem(m_hierarchy, &renamedItem) != FALSE;
            if (edit->item.pszText && hasItem && renamedItem.lParam != 0)
            {
                auto* entity = scene->world.FindEntity(static_cast<Scene::EntityId>(renamedItem.lParam));
                const std::string name = ToUtf8(edit->item.pszText);
                if (entity && !name.empty() && name != entity->name)
                {
                    const auto before = CaptureEntityState(scene->world, entity->id);
                    if (!before) return true;
                    entity->name = name;
                    scene->world.NotifyEntityChanged(entity->id);
                    const auto after = CaptureEntityState(scene->world, entity->id);
                    if (after)
                        RecordUndo(*scene, UndoCommand{L"Rename Object",
                            [before](Scene::Scene& target) { return RestoreEntityState(target, *before); },
                            [after](Scene::Scene& target) { return RestoreEntityState(target, *after); }});
                    scene->dirty = true;
                    RefreshHierarchy(scene);
                }
            }
            return true;
        }
        if (notification && notification->hwndFrom == m_assetBrowser && notification->code == NM_DBLCLK)
        {
            if (!scene || m_selectedEntity == 0 ||
                m_selectedWorldId != scene->world.GetWorldId() ||
                !scene->world.IsAlive(scene->world.GetHandle(m_selectedEntity))) return true;
            const int selected = ListView_GetNextItem(m_assetBrowser, -1, LVNI_SELECTED);
            if (selected < 0 || static_cast<std::size_t>(selected) >= m_assetRecords.size()) return true;
            const auto& asset = m_assetRecords[static_cast<std::size_t>(selected)];
            if (asset.type != Project::AssetType::Model) return true;
            scene->world.AddComponent<Scene::ModelComponent>(m_selectedEntity, Scene::ModelComponent{asset.id});
            scene->dirty = true;
            return true;
        }
        if (notification && notification->hwndFrom == m_audioSourceList && notification->code == LVN_ITEMCHANGED)
        {
            if (m_refreshingAudioSourceList) return true;
            const auto* change = reinterpret_cast<const NMLISTVIEW*>(notification);
            if ((change->uNewState & LVIS_SELECTED) == 0 || !scene ||
                static_cast<std::size_t>((std::max)(0, change->iItem)) == m_selectedAudioSourceIndex) return true;
            m_selectedAudioSourceIndex = static_cast<std::size_t>((std::max)(0, change->iItem));
            RefreshInspector(scene);
            return true;
        }
        if (!notification || notification->hwndFrom != m_hierarchy || notification->code != TVN_SELCHANGEDW)
            return false;
        if (m_refreshingHierarchy) return true;
        const auto* change = reinterpret_cast<const NMTREEVIEWW*>(notification);
        const auto previousSelection = m_selectedEntity;
        m_selectedEntity = static_cast<Scene::EntityId>(change->itemNew.lParam);
        if (previousSelection != m_selectedEntity) { (void)m_audioPreview.Stop(); m_selectedAudioSourceIndex = 0; }
        if (!scene) return true;

        RefreshInspector(scene);
        return true;
    }

    bool EditorPanels::HandleCommand(const WPARAM wParam, const LPARAM lParam, Scene::Scene* scene, Core::LinearArena* scratchMemory)
    {
        (void)lParam;
        const int command = LOWORD(wParam);
        if (command == GraphExplorerButtonId) { m_graphExplorerPanel.Show(); return true; }
        if (command == AssetViewTrashId) {
            if (!m_mediaLibrary) { if (m_assetStatus) SetWindowTextW(m_assetStatus, L"Open a project before viewing its trash."); return true; }
            m_showingTrash = !m_showingTrash;
            if (m_assetViewTrashButton) SetWindowTextW(m_assetViewTrashButton, m_showingTrash ? L"View Assets" : L"View Trash");
            if (m_assetImportButton) EnableWindow(m_assetImportButton, m_showingTrash ? FALSE : TRUE);
            if (m_assetRenameButton) EnableWindow(m_assetRenameButton, m_showingTrash ? FALSE : TRUE);
            if (m_assetCopyButton) EnableWindow(m_assetCopyButton, m_showingTrash ? FALSE : TRUE);
            if (m_assetTrashButton) EnableWindow(m_assetTrashButton, m_showingTrash ? FALSE : TRUE);
            if (m_assetMoveButton) EnableWindow(m_assetMoveButton, m_showingTrash ? FALSE : TRUE);
            if (m_assetRestoreButton) EnableWindow(m_assetRestoreButton, m_showingTrash ? TRUE : !m_lastTrashedAssetId.empty());
            if (m_assetSearch) EnableWindow(m_assetSearch, m_showingTrash ? FALSE : TRUE);
            if (m_assetTypeFilter) EnableWindow(m_assetTypeFilter, m_showingTrash ? FALSE : TRUE);
            if (m_assetSort) EnableWindow(m_assetSort, m_showingTrash ? FALSE : TRUE);
            if (m_assetRegistry) SetAssetCatalog(m_assetRegistry->GetAssets());
            else SetAssetCatalog({});
            return true;
        }
        if ((command == AssetSearchId && HIWORD(wParam) == EN_CHANGE) || (command == AssetTypeFilterId && HIWORD(wParam) == CBN_SELCHANGE) || (command == AssetSortId && HIWORD(wParam) == CBN_SELCHANGE)) {
            if (m_assetRegistry) SetAssetCatalog(m_assetRegistry->GetAssets());
            return true;
        }
        if (command >= AssetImportId && command <= AssetMoveId)
        {
            if (!m_mediaLibrary || !m_assetRegistry) {
                if (m_assetStatus) SetWindowTextW(m_assetStatus, L"Open a project before managing media.");
                return true;
            }
            auto refreshAssets = [&]() { SetAssetCatalog(m_assetRegistry->GetAssets()); };
            if (command == AssetImportId)
            {
                wchar_t selectedPath[MAX_PATH]{};
                OPENFILENAMEW dialog{};
                dialog.lStructSize = sizeof(dialog); dialog.hwndOwner = m_parent;
                dialog.lpstrFilter = L"Media and Assets (*.*)\0*.*\0\0";
                dialog.lpstrFile = selectedPath; dialog.nMaxFile = static_cast<DWORD>(std::size(selectedPath));
                dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
                if (!GetOpenFileNameW(&dialog)) return true;
                const auto result = m_mediaLibrary->Import(selectedPath);
                if (result.success) { refreshAssets(); SetWindowTextW(m_assetStatus, L"Import completed."); }
                else SetWindowTextW(m_assetStatus, (L"Import failed: " + FromUtf8(result.error)).c_str());
                return true;
            }
            const int selected = ListView_GetNextItem(m_assetBrowser, -1, LVNI_SELECTED);
            std::vector<std::string> selectedAssetIds;
            for (int row = selected; row >= 0; row = ListView_GetNextItem(m_assetBrowser, row, LVNI_SELECTED)) {
                LVITEMW selectedItem{}; selectedItem.mask = LVIF_PARAM; selectedItem.iItem = row;
                if (ListView_GetItem(m_assetBrowser, &selectedItem) && selectedItem.lParam >= 0 &&
                    static_cast<std::size_t>(selectedItem.lParam) < m_assetRecords.size())
                    selectedAssetIds.push_back(m_assetRecords[static_cast<std::size_t>(selectedItem.lParam)].id);
            }
            if (command == AssetRestoreId)
            {
                if (m_showingTrash) {
                    if (selectedAssetIds.empty()) { SetWindowTextW(m_assetStatus, L"Select one or more trash entries to restore."); return true; }
                    std::size_t restoredCount = 0; std::string firstError;
                    for (const auto& id : selectedAssetIds) { const auto result = m_mediaLibrary->Restore(id); if (result.success) ++restoredCount; else if (firstError.empty()) firstError = result.error; }
                    if (restoredCount) { if (m_assetRegistry) (void)m_assetRegistry->Scan(m_projectRoot, m_assetDirectory); SetAssetCatalog(m_assetRegistry ? m_assetRegistry->GetAssets() : std::vector<Project::AssetRecord>{}); }
                    const auto message = L"Restored " + std::to_wstring(restoredCount) + L" of " + std::to_wstring(selectedAssetIds.size()) + L" selected trash entries." + (firstError.empty() ? std::wstring{} : L" First error: " + FromUtf8(firstError));
                    SetWindowTextW(m_assetStatus, message.c_str());
                    return true;
                }
                if (m_lastTrashedAssetId.empty()) {
                    SetWindowTextW(m_assetStatus, L"No recently trashed item is available to restore in this session.");
                    return true;
                }
                const auto result = m_mediaLibrary->Restore(m_lastTrashedAssetId);
                if (result.success) {
                    m_lastTrashedAssetId.clear();
                    EnableWindow(m_assetRestoreButton, FALSE);
                    refreshAssets();
                    SetWindowTextW(m_assetStatus, L"Restore completed.");
                } else SetWindowTextW(m_assetStatus, (L"Restore failed: " + FromUtf8(result.error)).c_str());
                return true;
            }
            if (selectedAssetIds.empty()) {
                SetWindowTextW(m_assetStatus, L"Select one or more assets first.");
                return true;
            }
            const auto assetId = selectedAssetIds.front();
            if (command == AssetRenameId)
            {
                if (selectedAssetIds.size() != 1) { SetWindowTextW(m_assetStatus, L"Rename requires exactly one selected asset."); return true; }
                wchar_t newName[MAX_PATH]{};
                const auto currentName = m_assetRecords[static_cast<std::size_t>(selected)].relativePath.filename().wstring();
                wcscpy_s(newName, currentName.c_str());
                OPENFILENAMEW dialog{};
                dialog.lStructSize = sizeof(dialog); dialog.hwndOwner = m_parent;
                dialog.lpstrFilter = L"All Files (*.*)\0*.*\0\0";
                dialog.lpstrFile = newName; dialog.nMaxFile = static_cast<DWORD>(std::size(newName));
                const auto assetRoot = m_projectRoot / m_assetDirectory;
                dialog.lpstrInitialDir = assetRoot.c_str();
                dialog.Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
                if (!GetSaveFileNameW(&dialog)) return true;
                const auto result = m_mediaLibrary->Rename(assetId, std::filesystem::path(newName).filename());
                if (result.success) { refreshAssets(); SetWindowTextW(m_assetStatus, L"Rename completed."); }
                else SetWindowTextW(m_assetStatus, (L"Rename failed: " + FromUtf8(result.error)).c_str());
                return true;
            }
            if (command == AssetCopyId)
            {
                std::size_t succeeded = 0; std::string firstError;
                for (const auto& id : selectedAssetIds) { const auto result = m_mediaLibrary->Copy(id, m_assetDirectory); if (result.success) ++succeeded; else if (firstError.empty()) firstError = result.error; }
                if (succeeded) refreshAssets();
                const auto message = L"Copied " + std::to_wstring(succeeded) + L" of " + std::to_wstring(selectedAssetIds.size()) + L" selected assets." + (firstError.empty() ? std::wstring{} : L" First error: " + FromUtf8(firstError));
                SetWindowTextW(m_assetStatus, message.c_str());
                return true;
            }
            if (command == AssetTrashId)
            {
                std::size_t succeeded = 0; std::string firstError;
                for (const auto& id : selectedAssetIds) { const auto result = m_mediaLibrary->Trash(id); if (result.success) { ++succeeded; m_lastTrashedAssetId = id; } else if (firstError.empty()) firstError = result.error; }
                if (succeeded) { EnableWindow(m_assetRestoreButton, TRUE); refreshAssets(); }
                const auto message = L"Moved " + std::to_wstring(succeeded) + L" of " + std::to_wstring(selectedAssetIds.size()) + L" selected assets to trash." + (firstError.empty() ? std::wstring{} : L" First error: " + FromUtf8(firstError));
                SetWindowTextW(m_assetStatus, message.c_str());
                return true;
            }
            if (command == AssetMoveId)
            {
                if (selectedAssetIds.empty()) return true;
                BROWSEINFOW browse{};
                browse.hwndOwner = m_parent;
                browse.lpszTitle = L"Choose a destination folder inside the project's Assets directory";
                browse.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
                PIDLIST_ABSOLUTE selectedFolder = SHBrowseForFolderW(&browse);
                if (!selectedFolder) return true;
                wchar_t destination[MAX_PATH]{};
                const bool resolved = SHGetPathFromIDListW(selectedFolder, destination) != FALSE;
                CoTaskMemFree(selectedFolder);
                if (!resolved) {
                    SetWindowTextW(m_assetStatus, L"Move failed: destination folder could not be resolved.");
                    return true;
                }
                std::error_code pathError;
                const auto relativeDestination = std::filesystem::relative(std::filesystem::path(destination), m_projectRoot, pathError);
                if (pathError) {
                    SetWindowTextW(m_assetStatus, L"Move failed: destination is outside the project.");
                    return true;
                }
                std::size_t succeeded = 0; std::string firstError;
                for (const auto& id : selectedAssetIds) { const auto result = m_mediaLibrary->Move(id, relativeDestination); if (result.success) ++succeeded; else if (firstError.empty()) firstError = result.error; }
                if (succeeded) refreshAssets();
                const auto message = L"Moved " + std::to_wstring(succeeded) + L" of " + std::to_wstring(selectedAssetIds.size()) + L" selected assets." + (firstError.empty() ? std::wstring{} : L" First error: " + FromUtf8(firstError));
                SetWindowTextW(m_assetStatus, message.c_str());
                return true;
            }
        }
        if (m_runtime && m_runtime->IsPlaying())
        {
            Runtime::RuntimeAudioTransportCommand transport{};
            bool isTransport = true;
            if (command == InspectorAudioSeekButtonId)
            {
                wchar_t frameText[64]{};
                GetWindowTextW(m_audioSeekEdit, frameText, static_cast<int>(std::size(frameText)));
                wchar_t* end = nullptr;
                const unsigned long long frame = std::wcstoull(frameText, &end, 10);
                if (frameText[0] == L'-' || end == frameText || end[0] != 0 || !SeekSelectedAudio(scene, static_cast<std::uint64_t>(frame)))
                    SetWindowTextW(m_audioPlaybackStatus, L"Runtime seek failed: enter a valid frame within the selected source.");
                else RefreshAudioPlaybackState(scene);
                return true;
            }
            if (command == InspectorAudioPlayId) transport = Runtime::RuntimeAudioTransportCommand::Play;
            else if (command == InspectorAudioPauseId) transport = Runtime::RuntimeAudioTransportCommand::Pause;
            else if (command == InspectorAudioResumeId) transport = Runtime::RuntimeAudioTransportCommand::Resume;
            else if (command == InspectorAudioStopId || command == ContextStopPreviewId) transport = Runtime::RuntimeAudioTransportCommand::Stop;
            else if (command == InspectorAudioRestartId) transport = Runtime::RuntimeAudioTransportCommand::Restart;
            else if (command == InspectorAudioPreviewId || command == ContextPreviewAudioId)
            {
                if (!PreviewSelectedAudio(scene))
                    SetWindowTextW(m_audioPlaybackStatus, L"Play failed: selected source is unavailable.");
                else RefreshAudioPlaybackState(scene);
                return true;
            }
            else isTransport = false;
            if (isTransport)
            {
                if (!ControlSelectedAudio(scene, transport))
                    SetWindowTextW(m_audioPlaybackStatus, L"Transport command failed for the selected Audio Source.");
                else RefreshAudioPlaybackState(scene);
                return true;
            }
            return false;
        }
        if (command == ContextSelectId) return true;
        if (command == ContextRenameId)
        {
            const HTREEITEM item = m_hierarchy ? TreeView_GetSelection(m_hierarchy) : nullptr;
            if (item) TreeView_EditLabel(m_hierarchy, item);
            return true;
        }
        if (command == ContextDuplicateId || command == ContextCreateChildId)
        {
            if (!scene || !m_selectedEntity) return true;
            const auto* source = scene->world.FindEntity(m_selectedEntity);
            if (!source) return true;
            const std::string sourceName = source->name;
            const bool sourceEnabled = source->enabled;
            const Scene::EntityId sourceId = m_selectedEntity;
            const Scene::EntityId parent = command == ContextCreateChildId ? sourceId : scene->world.GetParent(sourceId);
            const bool copyComponents = command == ContextDuplicateId;
            const Scene::EntityId created = scene->world.CreateEntity(
                command == ContextCreateChildId ? "Child" : sourceName + " Copy");
            if (copyComponents && !scene->world.CopyEntityComponentsTo(sourceId, scene->world, created))
            {
                (void)scene->world.DestroyEntity(created);
                MessageBoxW(m_parent, L"The object contains a component that cannot be safely duplicated.", L"GPlatform", MB_OK | MB_ICONWARNING);
                return true;
            }
            if (copyComponents)
                if (auto* duplicateEntity = scene->world.FindEntity(created)) duplicateEntity->enabled = sourceEnabled;
            if (parent) (void)scene->world.SetParent(created, parent);
            const auto snapshot = CaptureEntityTree(scene->world, created);
            if (!snapshot)
            {
                (void)scene->world.DestroyEntity(created);
                MessageBoxW(m_parent, L"The new object could not be captured for safe Undo. The operation was cancelled.", L"GPlatform", MB_OK | MB_ICONWARNING);
                return true;
            }
            RecordUndo(*scene, UndoCommand{
                command == ContextCreateChildId ? L"Create Child Object" : L"Duplicate Object",
                [this, created](Scene::Scene& target)
                {
                    const bool removed = target.world.DestroyEntity(created);
                    if (removed && m_selectedEntity == created) m_selectedEntity = 0;
                    return removed;
                },
                [this, snapshot, created](Scene::Scene& target)
                {
                    const bool restored = RestoreEntityTree(target.world, *snapshot);
                    if (restored) m_selectedEntity = created;
                    return restored;
                }});
            m_selectedEntity = created;
            scene->world.NotifyEntityChanged(created);
            scene->dirty = true;
            RefreshHierarchy(scene);
            return true;
        }
        if (command == ContextDeleteId)
        {
            if (scene && m_selectedEntity)
            {
                const Scene::EntityId deleted = m_selectedEntity;
                const auto snapshot = CaptureEntityTree(scene->world, deleted);
                if (!snapshot)
                {
                    MessageBoxW(m_parent, L"The object contains a component that cannot be safely snapshotted. Delete was cancelled.", L"GPlatform", MB_OK | MB_ICONWARNING);
                    return true;
                }
                (void)m_audioPreview.Stop();
                if (scene->world.DestroyEntity(deleted))
                {
                    RecordUndo(*scene, UndoCommand{
                        L"Delete Object",
                        [this, snapshot, deleted](Scene::Scene& target)
                        {
                            const bool restored = RestoreEntityTree(target.world, *snapshot);
                            if (restored) m_selectedEntity = deleted;
                            return restored;
                        },
                        [this, deleted](Scene::Scene& target)
                        {
                            const bool removed = target.world.DestroyEntity(deleted);
                            if (removed && m_selectedEntity == deleted) m_selectedEntity = 0;
                            return removed;
                        }});
                    m_selectedEntity = 0;
                    scene->dirty = true;
                    RefreshHierarchy(scene);
                }
            }
            return true;
        }
        if (command == ContextDetachParentId)
        {
            if (!scene || !m_selectedEntity || scene->world.GetParent(m_selectedEntity) == 0) return true;
            const auto before = CaptureEntityState(scene->world, m_selectedEntity);
            if (!before || !scene->world.SetParent(m_selectedEntity, 0)) return true;
            const auto after = CaptureEntityState(scene->world, m_selectedEntity);
            if (after)
                RecordUndo(*scene, UndoCommand{L"Detach From Parent",
                    [before](Scene::Scene& target) { return RestoreEntityState(target, *before); },
                    [after](Scene::Scene& target) { return RestoreEntityState(target, *after); }});
            scene->dirty = true;
            RefreshHierarchy(scene);
            return true;
        }
        if (command == ContextToggleEnabledId)
        {
            if (scene)
            {
                auto* entity = scene->world.FindEntity(m_selectedEntity);
                if (entity)
                {
                    const auto before = CaptureEntityState(scene->world, m_selectedEntity);
                    if (!before) return true;
                    entity->enabled = !entity->enabled;
                    scene->world.NotifyEntityChanged(m_selectedEntity);
                    const auto after = CaptureEntityState(scene->world, m_selectedEntity);
                    if (after)
                    {
                        RecordUndo(*scene, UndoCommand{L"Toggle Object Enabled",
                            [before](Scene::Scene& target) { return RestoreEntityState(target, *before); },
                            [after](Scene::Scene& target) { return RestoreEntityState(target, *after); }});
                    }
                    scene->dirty = true;
                }
            }
            return true;
        }
        if (command >= ContextResetPositionId && command <= ContextPasteScaleId)
        {
            if (!scene) return true;
            auto* transform = scene->world.GetComponent<Scene::TransformComponent>(m_selectedEntity);
            if (!transform) return true;
            if (command == ContextCopyTransformId || command == ContextCopyPositionId ||
                command == ContextCopyRotationId || command == ContextCopyScaleId)
            {
                m_transformClipboard = *transform;
                SetWindowTextW(m_promptStatus, L"Transform copied.");
                return true;
            }
            if ((command == ContextPasteTransformId || command == ContextPastePositionId ||
                command == ContextPasteRotationId || command == ContextPasteScaleId) && !m_transformClipboard)
            {
                SetWindowTextW(m_promptStatus, L"Copy a transform before using Paste.");
                return true;
            }

            const auto before = CaptureEntityState(scene->world, m_selectedEntity);
            if (!before) return true;
            if (command == ContextResetPositionId)
                for (float& value : transform->position) value = 0.0f;
            else if (command == ContextResetRotationId)
                for (float& value : transform->rotation) value = 0.0f;
            else if (command == ContextResetScaleId)
                for (float& value : transform->scale) value = 1.0f;
            else if (command == ContextResetTransformId)
                *transform = Scene::TransformComponent{};
            else if (command == ContextPasteTransformId)
                *transform = *m_transformClipboard;
            else if (command == ContextPastePositionId)
                for (int axis = 0; axis < 3; ++axis) transform->position[axis] = m_transformClipboard->position[axis];
            else if (command == ContextPasteRotationId)
                for (int axis = 0; axis < 3; ++axis) transform->rotation[axis] = m_transformClipboard->rotation[axis];
            else if (command == ContextPasteScaleId)
                for (int axis = 0; axis < 3; ++axis) transform->scale[axis] = m_transformClipboard->scale[axis];

            scene->world.NotifyEntityChanged(m_selectedEntity);
            scene->world.NotifyComponentChanged<Scene::TransformComponent>(m_selectedEntity);
            const auto after = CaptureEntityState(scene->world, m_selectedEntity);
            if (after)
            {
                const std::wstring label = command == ContextResetPositionId ? L"Reset Position" :
                    command == ContextResetRotationId ? L"Reset Rotation" :
                    command == ContextResetScaleId ? L"Reset Scale" :
                    command == ContextResetTransformId ? L"Reset Transform" :
                    command == ContextPasteTransformId ? L"Paste Transform" :
                    command == ContextPastePositionId ? L"Paste Position" :
                    command == ContextPasteRotationId ? L"Paste Rotation" : L"Paste Scale";
                RecordUndo(*scene, UndoCommand{label,
                    [before](Scene::Scene& target) { return RestoreEntityState(target, *before); },
                    [after](Scene::Scene& target) { return RestoreEntityState(target, *after); }});
            }
            scene->dirty = true;
            RefreshInspector(scene);
            return true;
        }
        if (command == ContextAddAudioSourceId)
        {
            if (!scene || !scene->world.FindEntity(m_selectedEntity)) return true;
            const auto before = CaptureEntityState(scene->world, m_selectedEntity);
            if (!before) return true;
            auto* component = scene->world.GetComponent<Scene::AudioSourceComponent>(m_selectedEntity);
            if (!component) component = &scene->world.AddComponent<Scene::AudioSourceComponent>(m_selectedEntity);
            Scene::AudioSourceSettings source{};
            do
            {
                source.sourceId = "entity_" + std::to_string(m_selectedEntity) + "_audio_" +
                    std::to_string(m_audioSourceSerial++);
            } while (std::any_of(component->sources.begin(), component->sources.end(),
                [&](const Scene::AudioSourceSettings& existing) { return existing.sourceId == source.sourceId; }));
            component->sources.push_back(std::move(source));
            m_selectedAudioSourceIndex = component->sources.size() - 1;
            scene->world.NotifyEntityChanged(m_selectedEntity);
            const auto after = CaptureEntityState(scene->world, m_selectedEntity);
            if (after)
                RecordUndo(*scene, UndoCommand{L"Add Audio Source",
                    [before](Scene::Scene& target) { return RestoreEntityState(target, *before); },
                    [after](Scene::Scene& target) { return RestoreEntityState(target, *after); }});
            scene->dirty = true;
            RefreshInspector(scene);
            return true;
        }
        if (command == ContextRemoveAudioId)
        {
            if (scene)
            {
                auto* component = scene->world.GetComponent<Scene::AudioSourceComponent>(m_selectedEntity);
                if (component && m_selectedAudioSourceIndex < component->sources.size())
                {
                    const auto before = CaptureEntityState(scene->world, m_selectedEntity);
                    if (!before) return true;
                    if (HasUniqueAudioSourceId(*component, m_selectedAudioSourceIndex))
                        (void)m_audioPreview.RemoveSource(AudioSourcePreviewKey(scene->world, m_selectedEntity,
                            component->sources[m_selectedAudioSourceIndex].sourceId));
                    component->sources.erase(component->sources.begin() + static_cast<std::ptrdiff_t>(m_selectedAudioSourceIndex));
                    if (component->sources.empty())
                        (void)scene->world.RemoveComponent<Scene::AudioSourceComponent>(m_selectedEntity);
                    else
                        m_selectedAudioSourceIndex = (std::min)(m_selectedAudioSourceIndex, component->sources.size() - 1);
                    const auto after = CaptureEntityState(scene->world, m_selectedEntity);
                    if (after)
                        RecordUndo(*scene, UndoCommand{L"Remove Audio Source",
                            [before](Scene::Scene& target) { return RestoreEntityState(target, *before); },
                            [after](Scene::Scene& target) { return RestoreEntityState(target, *after); }});
                    scene->dirty = true;
                    RefreshInspector(scene);
                }
            }
            return true;
        }
        if (command == ContextPreviewAudioId)
        {
            if (!PreviewSelectedAudio(scene))
                MessageBoxW(m_parent, L"Audio preview could not start. Verify the asset and stop Play mode first.", L"GPlatform Audio", MB_OK | MB_ICONWARNING);
            return true;
        }
        if (command == ContextStopPreviewId)
        {
            if (!ControlSelectedAudio(scene, Runtime::RuntimeAudioTransportCommand::Stop))
                SetWindowTextW(m_audioPlaybackStatus, L"Stop failed: selected source is unavailable.");
            else RefreshAudioPlaybackState(scene);
            return true;
        }
        if (command >= ContextAudioAssetBaseId &&
            static_cast<std::size_t>(command - ContextAudioAssetBaseId) < m_contextAudioAssetGuids.size())
        {
            if (!scene || !scene->world.FindEntity(m_selectedEntity)) return true;
            const std::string& guid = m_contextAudioAssetGuids[static_cast<std::size_t>(command - ContextAudioAssetBaseId)];
            const auto before = CaptureEntityState(scene->world, m_selectedEntity);
            if (!before) return true;
            auto* component = scene->world.GetComponent<Scene::AudioSourceComponent>(m_selectedEntity);
            if (!component) component = &scene->world.AddComponent<Scene::AudioSourceComponent>(m_selectedEntity);
            if (component->sources.empty())
            {
                Scene::AudioSourceSettings source{};
                do
                {
                    source.sourceId = "entity_" + std::to_string(m_selectedEntity) + "_audio_" +
                        std::to_string(m_audioSourceSerial++);
                } while (std::any_of(component->sources.begin(), component->sources.end(),
                    [&](const Scene::AudioSourceSettings& existing) { return existing.sourceId == source.sourceId; }));
                source.assetGuid = guid;
                component->sources.push_back(std::move(source));
                m_selectedAudioSourceIndex = 0;
            }
            else
            {
                m_selectedAudioSourceIndex = (std::min)(m_selectedAudioSourceIndex, component->sources.size() - 1);
                auto& selectedSource = component->sources[m_selectedAudioSourceIndex];
                const bool duplicateSourceId = std::any_of(component->sources.begin(), component->sources.end(),
                    [&](const Scene::AudioSourceSettings& existing)
                    {
                        return &existing != &selectedSource && existing.sourceId == selectedSource.sourceId;
                    });
                if (!duplicateSourceId && !selectedSource.sourceId.empty())
                    (void)m_audioPreview.RemoveSource(AudioSourcePreviewKey(scene->world, m_selectedEntity,
                        selectedSource.sourceId));
                if (selectedSource.sourceId.empty() || duplicateSourceId)
                {
                    do
                    {
                        selectedSource.sourceId = "entity_" + std::to_string(m_selectedEntity) + "_audio_" +
                            std::to_string(m_audioSourceSerial++);
                    } while (std::any_of(component->sources.begin(), component->sources.end(),
                        [&](const Scene::AudioSourceSettings& existing)
                        {
                            return &existing != &selectedSource && existing.sourceId == selectedSource.sourceId;
                        }));
                }
                selectedSource.assetGuid = guid;
            }
            scene->world.NotifyEntityChanged(m_selectedEntity);
            const auto after = CaptureEntityState(scene->world, m_selectedEntity);
            if (after)
                RecordUndo(*scene, UndoCommand{L"Assign Audio Clip",
                    [before](Scene::Scene& target) { return RestoreEntityState(target, *before); },
                    [after](Scene::Scene& target) { return RestoreEntityState(target, *after); }});
            scene->dirty = true;
            RefreshInspector(scene);
            return true;
        }
        if (command >= SponsorLinkBaseId && command < SponsorLinkBaseId + 3)
        {
            ShellExecuteW(m_parent, L"open", L"https://example.com", nullptr, nullptr, SW_SHOWNORMAL);
            return true;
        }
        if (command >= ModelingToolBaseId && command < ModelingToolBaseId + ModelingToolCount)
        {
            const int tool=command-ModelingToolBaseId;
            if(tool==0)m_d3dViewport.SetSelectionMode(Modeling::SelectionMode::Vertex);
            else if(tool==1)m_d3dViewport.SetSelectionMode(Modeling::SelectionMode::Edge);
            else if(tool==2)m_d3dViewport.SetSelectionMode(Modeling::SelectionMode::Face);
            else if(tool==3)m_d3dViewport.SetTransformTool(Renderer::D3D11Viewport::TransformTool::Translate);
            else if(tool==4)m_d3dViewport.SetTransformTool(Renderer::D3D11Viewport::TransformTool::Rotate);
            else if(tool==5)m_d3dViewport.SetTransformTool(Renderer::D3D11Viewport::TransformTool::Scale);
            else if(tool==6)
            {
                m_modelingMesh=Modeling::PrimitiveFactory::Cube();
                (void)m_d3dViewport.SetModelingMesh(&m_modelingMesh);
                SetWindowTextW(m_viewportStatus,L"Modeling mesh active: click/drag to select, Shift adds to selection, right-drag orbits.");
            }
            else if(tool>=7 && tool<=10)
            {
                bool changed=false;
                if(tool==7) changed=Modeling::MeshOperations::ExtrudeFaces(m_modelingMesh,0.25f);
                else if(tool==8) changed=Modeling::MeshOperations::InsetFaces(m_modelingMesh,0.1f);
                else if(tool==9) changed=Modeling::MeshOperations::BevelSelectedEdges(m_modelingMesh,0.08f);
                else if(tool==10) changed=Modeling::MeshOperations::LoopCut(m_modelingMesh,0.5f);
                if(changed) m_d3dViewport.MarkModelingMeshDirty();
                SetWindowTextW(m_viewportStatus,changed?L"Topology operation applied.":L"Operation not applied: select compatible faces/edges first.");
            }
            else
            {
                wchar_t fileName[MAX_PATH]{};
                OPENFILENAMEW dialog{};
                dialog.lStructSize=sizeof(dialog); dialog.hwndOwner=m_parent;
                dialog.lpstrFilter=L"GPlatform Mesh (*.gpmesh)\0*.gpmesh\0All Files (*.*)\0*.*\0";
                dialog.lpstrFile=fileName; dialog.nMaxFile=MAX_PATH;
                dialog.lpstrDefExt=L"gpmesh"; dialog.Flags=OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
                std::filesystem::path projectMeshDirectory;
                if (!m_projectRoot.empty() && !m_assetDirectory.empty()) {
                    projectMeshDirectory = m_projectRoot / m_assetDirectory / L"Models";
                    std::error_code directoryError;
                    std::filesystem::create_directories(projectMeshDirectory, directoryError);
                    if (directoryError) projectMeshDirectory.clear();
                }
                if (!projectMeshDirectory.empty()) dialog.lpstrInitialDir=projectMeshDirectory.c_str();
                bool success=false;
                std::string error;
                if(tool==11)
                {
                    dialog.Flags|=OFN_OVERWRITEPROMPT;
                    if(GetSaveFileNameW(&dialog)) {
                        const std::filesystem::path destination(fileName);
                        bool insideProjectAssets = false;
                        if (!projectMeshDirectory.empty()) {
                            std::error_code relativeError;
                            const auto relative = std::filesystem::relative(destination, m_projectRoot / m_assetDirectory, relativeError);
                            insideProjectAssets = !relativeError && !relative.empty() &&
                                *relative.begin() != L"..";
                        }
                        if (m_projectRoot.empty() || m_assetDirectory.empty() || !insideProjectAssets) {
                            error = "Save the modeling mesh inside the open project's Assets directory.";
                        } else {
                            success=Modeling::MeshSerializer::Save(m_modelingMesh,destination,&error);
                            if (success && m_assetRegistry) {
                                success = m_assetRegistry->Scan(m_projectRoot, m_assetDirectory);
                                if (success) SetAssetCatalog(m_assetRegistry->GetAssets());
                            }
                        }
                    }
                }
                else
                {
                    dialog.Flags|=OFN_FILEMUSTEXIST;
                    if(GetOpenFileNameW(&dialog)) {
                        std::filesystem::path source(fileName);
                        std::filesystem::path loadPath=source;
                        if (!projectMeshDirectory.empty()) {
                            std::error_code relativeError;
                            const auto relative=std::filesystem::relative(source,m_projectRoot/m_assetDirectory,relativeError);
                            const bool insideProjectAssets=!relativeError && !relative.empty() && *relative.begin()!=L"..";
                            if (!insideProjectAssets) {
                                loadPath=projectMeshDirectory/source.filename();
                                const auto stem=source.stem().wstring();
                                const auto extension=source.extension().wstring();
                                for(unsigned suffix=1;std::filesystem::exists(loadPath);++suffix)
                                    loadPath=projectMeshDirectory/(stem+L"_"+std::to_wstring(suffix)+extension);
                                std::error_code copyError;
                                std::filesystem::copy_file(source,loadPath,std::filesystem::copy_options::none,copyError);
                                if(copyError) loadPath.clear();
                            }
                        }
                        if (!loadPath.empty()) {
                            success=Modeling::MeshSerializer::Load(m_modelingMesh,loadPath,&error);
                            if (success && m_assetRegistry && !m_projectRoot.empty())
                                success=m_assetRegistry->Scan(m_projectRoot,m_assetDirectory);
                            if (success && m_assetRegistry) SetAssetCatalog(m_assetRegistry->GetAssets());
                        }
                    }
                }
                if(success && tool==12) m_d3dViewport.MarkModelingMeshDirty();
                SetWindowTextW(m_viewportStatus,success?L"Native .gpmesh operation completed.":L"Mesh file operation cancelled or failed.");
            }
            return true;
        }
        if (command == PromptClearId)
        {
            SetWindowTextW(m_promptEdit, L"");
            SetWindowTextW(m_promptStatus, L"Description cleared. Configure an AI provider before applying natural-language changes.");
            return true;
        }
        if (command == PromptApplyId)
        {
            const int length = GetWindowTextLengthW(m_promptEdit);
            if (length <= 0 || !scene)
            {
                SetWindowTextW(m_promptStatus, L"Enter scene commands and open a scene first.");
                return true;
            }

            std::wstring instructions(static_cast<std::size_t>(length) + 1, L'\0');
            GetWindowTextW(m_promptEdit, instructions.data(), length + 1);
            instructions.resize(static_cast<std::size_t>(length));
            const auto report = Scene::SceneCommandProcessor::Apply(instructions, *scene, m_selectedEntity, scratchMemory);
            m_selectedEntity = report.selectedEntity;
            SetWindowTextW(m_promptStatus, report.summary.c_str());

            // Surface actionable diagnostics instead of reducing every failure to
            // the one-line status label. Keep the full report in the command history;
            // the editor dialog shows source locations and a bounded readable excerpt.
            if (!report.diagnostics.empty())
            {
                std::wstring feedback = report.summary + L"\n\nDiagnostics:";
                constexpr std::size_t MaximumVisibleDiagnostics = 12;
                const std::size_t visibleCount = (std::min)(
                    report.diagnostics.size(), MaximumVisibleDiagnostics);
                for (std::size_t index = 0; index < visibleCount; ++index)
                {
                    const auto& diagnostic = report.diagnostics[index];
                    feedback += L"\n[" + std::to_wstring(diagnostic.line) + L":" +
                        std::to_wstring(diagnostic.column) + L"] " + diagnostic.message;
                }
                if (report.diagnostics.size() > visibleCount)
                {
                    feedback += L"\n... " +
                        std::to_wstring(report.diagnostics.size() - visibleCount) +
                        L" additional diagnostic(s) are available in command history.";
                }

                const UINT icon = report.appliedCommands == 0 && report.rejectedCommands > 0
                    ? MB_ICONERROR : MB_ICONWARNING;
                MessageBoxW(m_parent, feedback.c_str(), L"GPlatform Command Feedback",
                    MB_OK | icon);
            }
            RefreshHierarchy(scene);
            return true;
        }

        if (command == InspectorAudioPlayId || command == InspectorAudioPauseId ||
            command == InspectorAudioResumeId || command == InspectorAudioRestartId)
        {
            Runtime::RuntimeAudioTransportCommand transport = Runtime::RuntimeAudioTransportCommand::Play;
            if (command == InspectorAudioPauseId) transport = Runtime::RuntimeAudioTransportCommand::Pause;
            else if (command == InspectorAudioResumeId) transport = Runtime::RuntimeAudioTransportCommand::Resume;
            else if (command == InspectorAudioRestartId) transport = Runtime::RuntimeAudioTransportCommand::Restart;
            if (!ControlSelectedAudio(scene, transport))
                SetWindowTextW(m_audioPlaybackStatus, L"Command failed: source unavailable or audio runtime not ready.");
            else RefreshAudioPlaybackState(scene);
            return true;
        }
        if (command == InspectorAudioSeekButtonId)
        {
            wchar_t frameText[64]{};
            GetWindowTextW(m_audioSeekEdit, frameText, static_cast<int>(std::size(frameText)));
            wchar_t* end = nullptr;
            const unsigned long long frame = std::wcstoull(frameText, &end, 10);
            if (frameText[0] == L'-' || end == frameText || *end != L'\0')
                SetWindowTextW(m_audioPlaybackStatus, L"Enter a valid non-negative PCM frame index.");
            else if (!SeekSelectedAudio(scene, static_cast<std::uint64_t>(frame)))
                SetWindowTextW(m_audioPlaybackStatus, L"Seek failed: source is not loaded or frame is outside its stream.");
            else
                RefreshAudioPlaybackState(scene);
            return true;
        }
        if (command == InspectorAudioApplyId)
        {
            if (!scene || !m_inspectorEditTarget.valid ||
                m_inspectorEditTarget.sceneId != scene->id ||
                m_inspectorEditTarget.selectionRevision != m_selectionRevision ||
                m_inspectorEditTarget.entity.id != m_selectedEntity ||
                !scene->world.IsAlive(m_inspectorEditTarget.entity) ||
                m_inspectorEditTarget.audioSourceId.empty()) return true;
            auto* component = scene->world.GetComponent<Scene::AudioSourceComponent>(m_inspectorEditTarget.entity.id);
            if (!component || component->sources.empty()) return true;
            const auto sourceIt = std::find_if(component->sources.begin(), component->sources.end(),
                [&](const Scene::AudioSourceSettings& item) { return item.sourceId == m_inspectorEditTarget.audioSourceId; });
            if (sourceIt == component->sources.end() ||
                std::count_if(component->sources.begin(), component->sources.end(),
                    [&](const Scene::AudioSourceSettings& item) { return item.sourceId == m_inspectorEditTarget.audioSourceId; }) != 1)
                return true;
            const std::size_t targetSourceIndex = static_cast<std::size_t>(std::distance(component->sources.begin(), sourceIt));
            wchar_t volumeText[48]{}, pitchText[48]{}, minText[48]{}, maxText[48]{}, dopplerText[48]{}, priorityText[48]{}, spatialBlendText[48]{};
            GetWindowTextW(m_audioVolumeEdit, volumeText, static_cast<int>(std::size(volumeText)));
            GetWindowTextW(m_audioPitchEdit, pitchText, static_cast<int>(std::size(pitchText)));
            GetWindowTextW(m_audioMinDistanceEdit, minText, static_cast<int>(std::size(minText)));
            GetWindowTextW(m_audioMaxDistanceEdit, maxText, static_cast<int>(std::size(maxText)));
            GetWindowTextW(m_audioDopplerEdit, dopplerText, static_cast<int>(std::size(dopplerText)));
            GetWindowTextW(m_audioPriorityEdit, priorityText, static_cast<int>(std::size(priorityText)));
            GetWindowTextW(m_audioSpatialBlendEdit, spatialBlendText, static_cast<int>(std::size(spatialBlendText)));
            wchar_t *volumeEnd = nullptr, *pitchEnd = nullptr, *minEnd = nullptr, *maxEnd = nullptr, *dopplerEnd = nullptr, *priorityEnd = nullptr, *spatialBlendEnd = nullptr;
            const float volume = std::wcstof(volumeText, &volumeEnd), pitch = std::wcstof(pitchText, &pitchEnd);
            const float minDistance = std::wcstof(minText, &minEnd), maxDistance = std::wcstof(maxText, &maxEnd);
            const float doppler = std::wcstof(dopplerText, &dopplerEnd), priority = std::wcstof(priorityText, &priorityEnd);
            const float spatialBlend = std::wcstof(spatialBlendText, &spatialBlendEnd);
            if (volumeEnd == volumeText || pitchEnd == pitchText || minEnd == minText || maxEnd == maxText ||
                dopplerEnd == dopplerText || priorityEnd == priorityText || spatialBlendEnd == spatialBlendText ||
                *volumeEnd || *pitchEnd || *minEnd || *maxEnd || *dopplerEnd || *priorityEnd || *spatialBlendEnd ||
                !std::isfinite(volume) || !std::isfinite(pitch) || !std::isfinite(minDistance) ||
                !std::isfinite(maxDistance) || !std::isfinite(doppler) || !std::isfinite(priority) || !std::isfinite(spatialBlend) ||
                volume < 0.0f || volume > 8.0f || pitch < 0.01f || pitch > 4.0f ||
                minDistance < 0.0f || maxDistance <= minDistance || doppler < 0.0f || doppler > 10.0f ||
                priority < 0.0f || priority > 1.0f || spatialBlend < 0.0f || spatialBlend > 1.0f)
            {
                MessageBoxW(m_parent, L"Check values: Volume 0..8, Pitch 0.01..4, Min Distance >= 0, Max > Min, Doppler 0..10, Priority 0..1, Spatial Blend 0..1.", L"Invalid Audio Settings", MB_OK | MB_ICONWARNING);
                return true;
            }
            const auto before = CaptureEntityState(scene->world, m_inspectorEditTarget.entity.id);
            if (!before) return true;
            auto& source = component->sources[targetSourceIndex];
            if (HasUniqueAudioSourceId(*component, targetSourceIndex))
                (void)m_audioPreview.RemoveSource(AudioSourcePreviewKey(
                    scene->world, m_inspectorEditTarget.entity.id, source.sourceId));
            wchar_t busText[128]{};
            const int busIndex = static_cast<int>(SendMessageW(m_audioBusCombo, CB_GETCURSEL, 0, 0));
            if (busIndex == CB_ERR)
            {
                MessageBoxW(m_parent, L"Select an Audio Bus before applying source settings.", L"Audio Routing", MB_OK | MB_ICONWARNING);
                return true;
            }
            SendMessageW(m_audioBusCombo, CB_GETLBTEXT, busIndex, reinterpret_cast<LPARAM>(busText));
            const std::string busName = ToUtf8(std::wstring(busText));
            if (busName.empty()) return true;
            if (m_runtime && !m_runtime->Audio().IsInitialized() && !m_runtime->InitializeAudio())
            {
                MessageBoxW(m_parent, L"Audio Engine could not be initialized; bus routing was not changed.", L"Audio Routing", MB_OK | MB_ICONWARNING);
                return true;
            }
            if (m_runtime && m_runtime->Audio().IsInitialized())
            {
                const auto existingBuses = m_runtime->Audio().GetBusNames();
                if (std::find(existingBuses.begin(), existingBuses.end(), busName) == existingBuses.end() &&
                    m_runtime->Audio().CreateBus(Audio::AudioBusConfig{busName, "Master", 1.0f}) == 0)
                {
                    MessageBoxW(m_parent, L"The selected bus does not exist and could not be created.", L"Audio Routing", MB_OK | MB_ICONWARNING);
                    return true;
                }
            }
            wchar_t displayName[257]{};
            GetWindowTextW(m_audioDisplayNameEdit, displayName, static_cast<int>(std::size(displayName)));
            source.displayName = ToUtf8(displayName);
            source.volume = volume; source.pitch = pitch; source.bus = busName;
            source.minDistance = minDistance; source.maxDistance = maxDistance;
            source.dopplerFactor = doppler; source.priority = priority; source.spatialBlend = spatialBlend;
            source.playOnAwake = IsDlgButtonChecked(m_inspector, InspectorAudioPlayOnAwakeId) == BST_CHECKED;
            source.looping = IsDlgButtonChecked(m_inspector, InspectorAudioLoopId) == BST_CHECKED;
            source.spatialized = spatialBlend > 0.0f;
            scene->world.NotifyEntityChanged(m_inspectorEditTarget.entity.id);
            const auto after = CaptureEntityState(scene->world, m_inspectorEditTarget.entity.id);
            if (after)
                RecordUndo(*scene, UndoCommand{L"Edit Audio Source",
                    [before](Scene::Scene& target) { return RestoreEntityState(target, *before); },
                    [after](Scene::Scene& target) { return RestoreEntityState(target, *after); }});
            scene->dirty = true;
            RefreshInspector(scene);
            return true;
        }
        if (command == InspectorAudioPreviewId)
        {
            if (!PreviewSelectedAudio(scene)) SetWindowTextW(m_audioStatus, L"Preview unavailable: check the clip and stop Play mode.");
            return true;
        }
        if (command == InspectorAudioStopId)
        {
            if (!ControlSelectedAudio(scene, Runtime::RuntimeAudioTransportCommand::Stop))
                SetWindowTextW(m_audioPlaybackStatus, L"Stop failed: selected source is unavailable.");
            else RefreshAudioPlaybackState(scene);
            return true;
        }
        if (command != InspectorApplyId || !scene) return false;
        if (!m_inspectorEditTarget.valid || m_inspectorEditTarget.sceneId != scene->id ||
            m_inspectorEditTarget.selectionRevision != m_selectionRevision ||
            m_inspectorEditTarget.entity.id != m_selectedEntity ||
            !scene->world.IsAlive(m_inspectorEditTarget.entity)) return true;
        const Scene::EntityId editEntityId = m_inspectorEditTarget.entity.id;
        auto* entity = scene->world.FindEntity(editEntityId);
        auto* transform = scene->world.GetComponent<Scene::TransformComponent>(editEntityId);
        if (!entity || !transform) return true;
        const auto beforeTransform = CaptureEntityState(scene->world, editEntityId);
        if (!beforeTransform) return true;

        wchar_t name[256]{};
        GetWindowTextW(m_nameEdit, name, static_cast<int>(std::size(name)));
        if (name[0] != L'\0')
            entity->name = ToUtf8(name);

        for (int i = 0; i < 3; ++i)
        {
            wchar_t value[64]{};
            wchar_t* end = nullptr;
            GetWindowTextW(m_positionEdits[i], value, static_cast<int>(std::size(value)));
            float parsed = wcstof(value, &end);
            if (end != value && *end == L'\0' && std::isfinite(parsed))
                transform->position[i] = parsed;

            GetWindowTextW(m_rotationEdits[i], value, static_cast<int>(std::size(value)));
            end = nullptr; parsed = wcstof(value, &end);
            if (end != value && *end == L'\0' && std::isfinite(parsed))
                transform->rotation[i] = parsed;

            GetWindowTextW(m_scaleEdits[i], value, static_cast<int>(std::size(value)));
            end = nullptr; parsed = wcstof(value, &end);
            if (end != value && *end == L'\0' && std::isfinite(parsed))
                transform->scale[i] = parsed;
        }
        scene->world.NotifyEntityChanged(editEntityId);
        scene->world.NotifyComponentChanged<Scene::TransformComponent>(editEntityId);
        const auto afterTransform = CaptureEntityState(scene->world, editEntityId);
        if (afterTransform)
            RecordUndo(*scene, UndoCommand{L"Edit Object Transform",
                [beforeTransform](Scene::Scene& target) { return RestoreEntityState(target, *beforeTransform); },
                [afterTransform](Scene::Scene& target) { return RestoreEntityState(target, *afterTransform); }});
        scene->dirty = true;
        RefreshHierarchy(scene);
        return true;
    }
}
