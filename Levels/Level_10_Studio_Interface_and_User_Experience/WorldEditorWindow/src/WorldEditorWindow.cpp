#include "GPlatform/Editor/WorldEditorWindow.hpp"
#include "GPlatform/Scene/MultiWorldManager.hpp"
#include "GPlatform/Scene/WorldHierarchyManager.hpp"
#include "GPlatform/Scene/WorldPersistenceSystem.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Scene/TransformComponent.hpp"
#include "GPlatform/Scene/SceneManager.hpp"

#include <commdlg.h>
#include <commctrl.h>
#include <algorithm>
#include <cstdint>
#include <cwchar>
#include <cmath>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Editor
{
namespace
{
    constexpr wchar_t ClassName[] = L"GPlatform.WorldEditor.Window";
    constexpr UINT_PTR WorldTickTimerId = 15050;
    constexpr int WorldListId = 15001, EntityListId = 15002, WorldNameId = 15003,
        EntityNameId = 15004, StatusId = 15005;
    constexpr int CreateWorldId = 15010, ActivateWorldId = 15011, InitializeWorldId = 15012,
        StartWorldId = 15013, PauseWorldId = 15014, ResumeWorldId = 15015,
        StopWorldId = 15016, DestroyWorldId = 15017, ResetWorldId = 15018, CreateEntityId = 15020,
        DeleteEntityId = 15021, RenameEntityId = 15022, AddTransformId = 15023,
        RemoveTransformId = 15024, SaveWorldId = 15030, LoadWorldId = 15031, ValidateWorldId = 15032,
        ApplyWorldId = 15033, ImportActiveSceneId = 15042, ParentIdEdit = 15034, ReparentEntityId = 15035,
        EnableSubtreeId = 15036, DisableSubtreeId = 15037, TransformXId = 15038,
        TransformYId = 15039, TransformZId = 15040, ApplyTransformId = 15041;

    HWND g_window = nullptr, g_worlds = nullptr, g_entities = nullptr,
        g_worldName = nullptr, g_entityName = nullptr, g_status = nullptr, g_parentId = nullptr;
    HWND g_transformFields[3]{};
    HINSTANCE g_instance = nullptr;
    Scene::SceneManager* g_scenes = nullptr;
    std::function<void()> g_onSceneApplied;
    Scene::MultiWorldManager g_manager;
    Scene::WorldPersistenceSystem g_persistence;
    std::uint64_t g_nextWorld = 1;
    std::vector<std::string> g_worldIds;

    HWND Control(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style,
        int x, int y, int w, int h, int id)
    {
        return CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style,
            x, y, w, h, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
            g_instance, nullptr);
    }

    std::string Utf8(const std::wstring& value)
    {
        if (value.empty()) return {};
        const int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
            static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
        if (count <= 0) return {};
        std::string result(static_cast<std::size_t>(count), '\0');
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
            static_cast<int>(value.size()), result.data(), count, nullptr, nullptr);
        return result;
    }

    std::wstring ReadText(HWND control)
    {
        const int length = GetWindowTextLengthW(control);
        std::wstring value(static_cast<std::size_t>((std::max)(0, length)) + 1, L'\0');
        const int copied = GetWindowTextW(control, value.data(), length + 1);
        value.resize(static_cast<std::size_t>((std::max)(0, copied)));
        return value;
    }

    void Status(const std::wstring& message)
    {
        if (g_status) SetWindowTextW(g_status, message.c_str());
    }

    std::string SelectedWorldId()
    {
        const LRESULT index = SendMessageW(g_worlds, LB_GETCURSEL, 0, 0);
        return index >= 0 && static_cast<std::size_t>(index) < g_worldIds.size()
            ? g_worldIds[static_cast<std::size_t>(index)] : std::string{};
    }

    Scene::World* SelectedWorld()
    {
        const auto id = SelectedWorldId();
        return id.empty() ? nullptr : g_manager.GetWorld(id);
    }

    Scene::EntityId SelectedEntity()
    {
        const LRESULT index = SendMessageW(g_entities, LB_GETCURSEL, 0, 0);
        if (index == LB_ERR) return 0;
        return static_cast<Scene::EntityId>(SendMessageW(g_entities, LB_GETITEMDATA,
            static_cast<WPARAM>(index), 0));
    }

    void RefreshWorlds(const std::string& preferred = {})
    {
        if (!g_worlds) return;
        SendMessageW(g_worlds, LB_RESETCONTENT, 0, 0);
        g_worldIds.clear();
        const auto worlds = g_manager.ListWorlds();
        for (const auto& world : worlds)
        {
            const wchar_t* state = L"Created";
            switch (world.state)
            {
            case Scene::WorldLifecycleState::Ready: state = L"Ready"; break;
            case Scene::WorldLifecycleState::Running: state = L"Running"; break;
            case Scene::WorldLifecycleState::Paused: state = L"Paused"; break;
            case Scene::WorldLifecycleState::Stopped: state = L"Stopped"; break;
            case Scene::WorldLifecycleState::Failed: state = L"Failed"; break;
            case Scene::WorldLifecycleState::Disposed: state = L"Disposed"; break;
            default: break;
            }
            const std::wstring label = std::wstring(world.name.begin(), world.name.end()) +
                L"  [" + state + L"]  entities: " + std::to_wstring(world.entityCount);
            const LRESULT index = SendMessageW(g_worlds, LB_ADDSTRING, 0,
                reinterpret_cast<LPARAM>(label.c_str()));
            if (index != LB_ERR && index != LB_ERRSPACE)
            {
                g_worldIds.push_back(world.id);
                if (world.id == preferred || (preferred.empty() && world.id == g_manager.ActiveWorldId()))
                    SendMessageW(g_worlds, LB_SETCURSEL, static_cast<WPARAM>(index), 0);
            }
        }
        if (SendMessageW(g_worlds, LB_GETCURSEL, 0, 0) == LB_ERR && !g_worldIds.empty())
            SendMessageW(g_worlds, LB_SETCURSEL, 0, 0);
    }

    void RefreshEntities()
    {
        if (!g_entities) return;
        SendMessageW(g_entities, LB_RESETCONTENT, 0, 0);
        Scene::World* world = SelectedWorld();
        if (!world) return;
        for (const auto& entity : world->GetEntities())
        {
            std::wstring label = std::to_wstring(entity.id) + L"  " +
                std::wstring(entity.name.begin(), entity.name.end());
            if (!entity.enabled) label += L"  [disabled]";
            if (world->HasComponent<Scene::TransformComponent>(entity.id)) label += L"  [Transform]";
            if (world->HasComponent<Scene::ModelComponent>(entity.id)) label += L"  [Model]";
            if (world->HasComponent<Scene::MaterialComponent>(entity.id)) label += L"  [Material]";
            if (world->HasComponent<Scene::TextureComponent>(entity.id)) label += L"  [Texture]";
            const LRESULT index = SendMessageW(g_entities, LB_ADDSTRING, 0,
                reinterpret_cast<LPARAM>(label.c_str()));
            if (index != LB_ERR && index != LB_ERRSPACE)
                SendMessageW(g_entities, LB_SETITEMDATA, static_cast<WPARAM>(index),
                    static_cast<LPARAM>(entity.id));
        }
    }

    void Refresh()
    {
        const auto selected = SelectedWorldId();
        RefreshWorlds(selected);
        RefreshEntities();
    }

    bool ImportActiveScene(const bool reportStatus)
    {
        if (!g_scenes)
        {
            if (reportStatus) Status(L"Scene integration is unavailable: SceneManager was not supplied.");
            return false;
        }
        const Scene::Scene* source = g_scenes->GetCurrentScene();
        if (!source)
        {
            if (reportStatus) Status(L"There is no active editor scene to import.");
            return false;
        }

        const std::string importedId = "editor-scene-" + std::to_string(g_nextWorld++);
        std::string error;
        const std::string importedName = source->name.empty()
            ? "Active Editor Scene" : Utf8(source->name);
        if (!g_manager.CreateWorld(importedId, importedName, &error) ||
            !g_manager.InitializeWorld(importedId, &error))
        {
            if (g_manager.ContainsWorld(importedId))
                (void)g_manager.DestroyWorld(importedId);
            if (reportStatus) Status(std::wstring(error.begin(), error.end()));
            return false;
        }

        Scene::World* destination = g_manager.GetWorld(importedId);
        bool copied = destination != nullptr;
        for (const auto& entity : source->world.GetEntities())
        {
            if (!copied) break;
            const auto newId = destination->CreateEntity(entity.name, entity.id);
            if (auto* created = destination->FindEntity(newId))
                created->enabled = entity.enabled;
            copied = source->world.CopyEntityComponentsTo(entity.id, *destination, newId);
        }
        if (copied)
        {
            for (const auto& entity : source->world.GetEntities())
            {
                const auto parent = source->world.GetParent(entity.id);
                if (parent != 0 && !destination->SetParent(entity.id, parent))
                {
                    copied = false;
                    break;
                }
            }
        }
        if (!copied)
        {
            (void)g_manager.DestroyWorld(importedId);
            if (reportStatus)
                Status(L"Active scene import failed while copying entities, components, or hierarchy.");
            return false;
        }

        (void)g_manager.SetActiveWorld(importedId, &error);
        RefreshWorlds(importedId);
        RefreshEntities();
        if (reportStatus)
            Status(L"Active editor scene imported into an isolated managed world. Apply to Editor Scene commits edits back.");
        return true;
    }

    std::filesystem::path ChooseSnapshot(bool save)
    {
        wchar_t path[MAX_PATH]{};
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = g_window;
        dialog.lpstrFilter = L"GPlatform World Snapshot (*.gscene)\0*.gscene\0All Files (*.*)\0*.*\0\0";
        dialog.lpstrFile = path;
        dialog.nMaxFile = MAX_PATH;
        dialog.lpstrDefExt = L"gscene";
        dialog.Flags = OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
        return (save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog))
            ? std::filesystem::path(path) : std::filesystem::path{};
    }

    void HandleCommand(int id)
    {
        std::string error;
        const std::string worldId = SelectedWorldId();
        Scene::World* world = SelectedWorld();
        switch (id)
        {
        case CreateWorldId:
        {
            const std::string name = Utf8(ReadText(g_worldName));
            const std::string newId = "editor-world-" + std::to_string(g_nextWorld++);
            if (!g_manager.CreateWorld(newId, name.empty() ? newId : name, &error) ||
                !g_manager.InitializeWorld(newId, &error))
            { Status(std::wstring(error.begin(), error.end())); return; }
            (void)g_manager.SetActiveWorld(newId, &error);
            RefreshWorlds(newId); RefreshEntities(); Status(L"World created and initialized.");
            return;
        }
        case ActivateWorldId:
            if (!worldId.empty() && g_manager.SetActiveWorld(worldId, &error))
                Status(L"Selected world is now active.");
            break;
        case InitializeWorldId:
            if (!worldId.empty() && g_manager.InitializeWorld(worldId, &error))
                Status(L"World initialized.");
            break;
        case StartWorldId:
            if (!worldId.empty() && g_manager.StartWorld(worldId, &error)) Status(L"World started.");
            break;
        case PauseWorldId:
            if (!worldId.empty() && g_manager.PauseWorld(worldId, &error)) Status(L"World paused.");
            break;
        case ResumeWorldId:
            if (!worldId.empty() && g_manager.ResumeWorld(worldId, &error)) Status(L"World resumed.");
            break;
        case StopWorldId:
            if (!worldId.empty() && g_manager.StopWorld(worldId, &error)) Status(L"World stopped.");
            break;
        case ResetWorldId:
            if (!worldId.empty() && g_manager.ResetWorld(worldId, &error))
            { Refresh(); Status(L"World reset and reinitialized with a new runtime identity."); return; }
            break;
        case DestroyWorldId:
            if (!worldId.empty() && g_manager.DestroyWorld(worldId, &error))
            { Refresh(); Status(L"World destroyed; its owned runtime resources were released."); return; }
            break;
        case CreateEntityId:
            if (world)
            {
                const std::string name = Utf8(ReadText(g_entityName));
                const auto entity = world->CreateEntity(name.empty() ? "Entity" : name);
                world->AddComponent<Scene::TransformComponent>(entity);
                RefreshEntities(); Status(L"Entity created with a live Transform component."); return;
            }
            break;
        case DeleteEntityId:
            if (world && world->DestroyEntity(SelectedEntity()))
            { Refresh(); Status(L"Entity and its components destroyed."); return; }
            break;
        case RenameEntityId:
            if (world)
                if (auto* entity = world->FindEntity(SelectedEntity()))
                {
                    const std::string name = Utf8(ReadText(g_entityName));
                    if (!name.empty()) { entity->name = name; RefreshEntities(); Status(L"Entity renamed."); return; }
                }
            break;
        case ApplyTransformId:
            if (world && SelectedEntity())
            {
                float values[3]{};
                for (int axis = 0; axis < 3; ++axis)
                {
                    const auto text = ReadText(g_transformFields[axis]);
                    wchar_t* end = nullptr;
                    values[axis] = std::wcstof(text.c_str(), &end);
                    if (text.empty() || end != text.c_str() + text.size() || !std::isfinite(values[axis]))
                    { Status(L"Transform coordinates must be finite numbers."); return; }
                }
                auto* transform = world->GetComponent<Scene::TransformComponent>(SelectedEntity());
                if (!transform) transform = &world->AddComponent<Scene::TransformComponent>(SelectedEntity());
                for (int axis = 0; axis < 3; ++axis) transform->position[axis] = values[axis];
                RefreshEntities(); Status(L"Selected entity transform updated in the live World."); return;
            }
            break;
        case ReparentEntityId:
            if (world && SelectedEntity())
            {
                const auto text = ReadText(g_parentId);
                wchar_t* end = nullptr;
                const auto parent = std::wcstoull(text.c_str(), &end, 10);
                if (text.empty() || end != text.c_str() + text.size())
                { Status(L"Parent ID must be a valid entity ID (use 0 to detach)."); return; }
                if (world->SetParent(SelectedEntity(), static_cast<Scene::EntityId>(parent)))
                { RefreshEntities(); Status(L"Entity hierarchy updated."); return; }
                Status(L"Reparenting rejected: check the parent ID and avoid hierarchy cycles."); return;
            }
            break;
        case EnableSubtreeId:
        case DisableSubtreeId:
            if (world && SelectedEntity())
            {
                Scene::WorldHierarchyManager hierarchy(*world);
                if (hierarchy.SetEnabledRecursively(SelectedEntity(), id == EnableSubtreeId))
                { RefreshEntities(); Status(L"Selected entity subtree enabled state updated."); return; }
            }
            break;
        case AddTransformId:
            if (world && SelectedEntity() && !world->HasComponent<Scene::TransformComponent>(SelectedEntity()))
            { world->AddComponent<Scene::TransformComponent>(SelectedEntity()); RefreshEntities(); Status(L"Transform component added."); return; }
            break;
        case RemoveTransformId:
            if (world && SelectedEntity() && world->RemoveComponent<Scene::TransformComponent>(SelectedEntity()))
            { RefreshEntities(); Status(L"Transform component removed."); return; }
            break;
        case SaveWorldId:
            if (world)
            {
                const auto path = ChooseSnapshot(true);
                if (path.empty()) return;
                const auto result = g_persistence.Save(*world, worldId, L"Editor World", path);
                Status(result ? L"World snapshot saved." : std::wstring(result.error.begin(), result.error.end()));
                return;
            }
            break;
        case LoadWorldId:
            if (world)
            {
                const auto path = ChooseSnapshot(false);
                if (path.empty()) return;
                // Load into a staging World first. Replacing the World's identity in-place
                // would invalidate MultiWorldManager's runtime-isolation registration.
                Scene::Scene candidate;
                const auto loaded = g_persistence.Load(candidate.world, path);
                if (!loaded)
                { Status(std::wstring(loaded.error.begin(), loaded.error.end())); return; }
                const std::string importedId = "editor-import-" + std::to_string(g_nextWorld++);
                if (!g_manager.CreateWorld(importedId, path.stem().string(), &error) ||
                    !g_manager.InitializeWorld(importedId, &error))
                {
                    if (g_manager.ContainsWorld(importedId)) (void)g_manager.DestroyWorld(importedId);
                    Status(std::wstring(error.begin(), error.end())); return;
                }
                Scene::World* imported = g_manager.GetWorld(importedId);
                bool copied = imported != nullptr;
                for (const auto& entity : candidate.world.GetEntities())
                {
                    if (!copied) break;
                    const auto newId = imported->CreateEntity(entity.name, entity.id);
                    if (auto* created = imported->FindEntity(newId)) created->enabled = entity.enabled;
                    copied = candidate.world.CopyEntityComponentsTo(entity.id, *imported, newId);
                }
                if (copied)
                {
                    for (const auto& entity : candidate.world.GetEntities())
                    {
                        const auto parent = candidate.world.GetParent(entity.id);
                        if (parent != 0 && !imported->SetParent(entity.id, parent))
                        { copied = false; break; }
                    }
                }
                if (!copied)
                {
                    (void)g_manager.DestroyWorld(importedId);
                    Status(L"Snapshot entities or hierarchy could not be copied into a managed world."); return;
                }
                (void)g_manager.SetActiveWorld(importedId);
                RefreshWorlds(importedId); RefreshEntities();
                Status(L"Snapshot imported as a new managed world; runtime identity and isolation remain valid.");
                return;
            }
            break;
        case ImportActiveSceneId:
            (void)ImportActiveScene(true);
            return;
        case ApplyWorldId:
            if (world && g_scenes)
            {
                Scene::Scene candidate;
                candidate.id = worldId;
                candidate.name = L"World Editor World";
                bool copied = true;
                for (const auto& entity : world->GetEntities())
                {
                    const auto id = candidate.world.CreateEntity(entity.name, entity.id);
                    if (auto* created = candidate.world.FindEntity(id)) created->enabled = entity.enabled;
                    if (!world->CopyEntityComponentsTo(entity.id, candidate.world, id))
                    { copied = false; break; }
                }
                if (copied)
                {
                    for (const auto& entity : world->GetEntities())
                    {
                        const auto parent = world->GetParent(entity.id);
                        if (parent != 0 && !candidate.world.SetParent(entity.id, parent))
                        { copied = false; break; }
                    }
                }
                if (!copied || !g_scenes->ReplaceCurrentScene(std::move(candidate)))
                { Status(L"Could not apply the selected world to the active editor scene."); return; }
                if (g_onSceneApplied) g_onSceneApplied();
                Status(L"Selected world is now the active editor scene. Save the scene to persist the change.");
                return;
            }
            break;
        case ValidateWorldId:
            if (world)
            {
                Scene::WorldHierarchyManager hierarchy(*world);
                const auto report = hierarchy.Validate();
                if (report.IsValid()) Status(L"World hierarchy is valid.");
                else Status(std::wstring(report.errors.front().begin(), report.errors.front().end()));
                return;
            }
            break;
        default: return;
        }
        if (!error.empty()) Status(std::wstring(error.begin(), error.end()));
        else Status(L"Select a world and, where required, an entity first.");
        Refresh();
    }

    LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        switch (message)
        {
        case WM_CREATE:
        {
            g_window = window;
            g_worldName = Control(window, L"EDIT", L"New World", WS_BORDER | ES_AUTOHSCROLL, 12, 12, 250, 26, WorldNameId);
            Control(window, L"BUTTON", L"Create World", BS_PUSHBUTTON, 270, 12, 112, 26, CreateWorldId);
            Control(window, L"STATIC", L"WORLDS", SS_LEFT, 12, 48, 360, 20, 0);
            g_worlds = Control(window, L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | LBS_NOTIFY, 12, 70, 370, 230, WorldListId);
            const struct { int id; const wchar_t* text; int x; int y; int w; } worldButtons[] = {
                {ActivateWorldId,L"Set Active",12,310,86},{InitializeWorldId,L"Initialize",104,310,82},
                {StartWorldId,L"Start",192,310,64},{PauseWorldId,L"Pause",262,310,64},
                {ResumeWorldId,L"Resume",332,310,72},{StopWorldId,L"Stop",410,310,64},
                {DestroyWorldId,L"Destroy",480,310,76},{ResetWorldId,L"Reset",562,310,64}};
            for (const auto& b : worldButtons) Control(window,L"BUTTON",b.text,BS_PUSHBUTTON,b.x,b.y,b.w,26,b.id);
            Control(window, L"STATIC", L"ENTITIES / COMPONENTS", SS_LEFT, 400, 48, 400, 20, 0);
            g_entities = Control(window, L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | LBS_NOTIFY, 400, 70, 430, 230, EntityListId);
            g_entityName = Control(window, L"EDIT", L"Entity", WS_BORDER | ES_AUTOHSCROLL, 400, 310, 180, 26, EntityNameId);
            Control(window,L"STATIC",L"Position X",SS_LEFT,400,340,65,18,0);
            Control(window,L"STATIC",L"Y",SS_LEFT,485,340,20,18,0);
            Control(window,L"STATIC",L"Z",SS_LEFT,570,340,20,18,0);
            g_transformFields[0] = Control(window,L"EDIT",L"0",WS_BORDER | ES_AUTOHSCROLL,400,358,78,24,TransformXId);
            g_transformFields[1] = Control(window,L"EDIT",L"0",WS_BORDER | ES_AUTOHSCROLL,485,358,78,24,TransformYId);
            g_transformFields[2] = Control(window,L"EDIT",L"0",WS_BORDER | ES_AUTOHSCROLL,570,358,78,24,TransformZId);
            Control(window,L"BUTTON",L"Apply Transform",BS_PUSHBUTTON,654,358,130,24,ApplyTransformId);
            Control(window,L"STATIC",L"Parent ID (0 detaches)",SS_LEFT,400,390,135,18,0);
            g_parentId = Control(window,L"EDIT",L"0",WS_BORDER | ES_AUTOHSCROLL,400,408,120,24,ParentIdEdit);
            Control(window,L"BUTTON",L"Set Parent",BS_PUSHBUTTON,526,408,90,24,ReparentEntityId);
            Control(window,L"BUTTON",L"Enable Subtree",BS_PUSHBUTTON,620,408,105,24,EnableSubtreeId);
            Control(window,L"BUTTON",L"Disable Subtree",BS_PUSHBUTTON,729,408,112,24,DisableSubtreeId);
            const struct { int id; const wchar_t* text; int x; int w; } snapshotButtons[] = {
                {SaveWorldId,L"Save Snapshot",12,120},{LoadWorldId,L"Load Snapshot",140,120},
                {ValidateWorldId,L"Validate Hierarchy",268,150},{ApplyWorldId,L"Apply to Editor Scene",428,170},
                {ImportActiveSceneId,L"Import Active Scene",610,180}};
            for (const auto& b : snapshotButtons)
                Control(window,L"BUTTON",b.text,BS_PUSHBUTTON,b.x,446,b.w,26,b.id);
            g_status = Control(window, L"STATIC", L"Connecting to the active editor scene...", SS_LEFT, 12, 478, 820, 28, StatusId);
            if (g_manager.WorldCount() == 0)
            {
                if (!ImportActiveScene(false))
                    Status(L"No managed worlds yet. Open a scene, then use Import Active Scene or Create World.");
            }
            RefreshWorlds(); RefreshEntities();
            SetTimer(window, WorldTickTimerId, 16, nullptr);
            return 0;
        }
        case WM_TIMER:
            if (wParam == WorldTickTimerId && g_manager.WorldCount() > 0)
            {
                std::string error;
                if (!g_manager.TickAll(0.016f, &error) && !error.empty())
                    Status(std::wstring(error.begin(), error.end()));
                RefreshWorlds(SelectedWorldId());
                return 0;
            }
            break;
        case WM_COMMAND:
            if (LOWORD(wParam) == WorldListId && HIWORD(wParam) == LBN_SELCHANGE)
            { RefreshEntities(); return 0; }
            if (LOWORD(wParam) == EntityListId && HIWORD(wParam) == LBN_SELCHANGE)
            {
                if (Scene::World* world = SelectedWorld())
                    if (const auto* entity = world->FindEntity(SelectedEntity()))
                    {
                        const std::wstring name(entity->name.begin(), entity->name.end());
                        SetWindowTextW(g_entityName, name.c_str());
                        if (const auto* transform = world->GetComponent<Scene::TransformComponent>(entity->id))
                        {
                            for (int axis = 0; axis < 3; ++axis)
                            {
                                const auto value = std::to_wstring(transform->position[axis]);
                                SetWindowTextW(g_transformFields[axis], value.c_str());
                            }
                        }
                        SetWindowTextW(g_parentId, std::to_wstring(world->GetParent(entity->id)).c_str());
                    }
                return 0;
            }
            HandleCommand(LOWORD(wParam)); return 0;
        case WM_CLOSE: DestroyWindow(window); return 0;
        case WM_DESTROY: KillTimer(window, WorldTickTimerId); g_window = nullptr; g_worlds = nullptr; g_entities = nullptr; return 0;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

bool ShowWorldEditorWindow(HWND owner, HINSTANCE instance, Scene::SceneManager* scenes, std::function<void()> onSceneApplied)
{
    if (g_window) { ShowWindow(g_window, SW_SHOW); SetForegroundWindow(g_window); return true; }
    g_instance = instance;
    g_scenes = scenes;
    g_onSceneApplied = std::move(onSceneApplied);
    WNDCLASSEXW wc{}; wc.cbSize = sizeof(wc); wc.lpfnWndProc = Procedure;
    wc.hInstance = instance; wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1); wc.lpszClassName = ClassName;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    HWND window = CreateWindowExW(WS_EX_TOOLWINDOW, ClassName, L"GPlatform — World Editor",
        WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, 860, 600,
        owner, nullptr, instance, nullptr);
    return window != nullptr;
}

void CloseWorldEditorWindow() noexcept
{
    if (g_window) DestroyWindow(g_window);
}
}
