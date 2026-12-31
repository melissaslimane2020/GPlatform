#include "GPlatform/Core/Logger.hpp"
#include "GPlatform/Core/EngineRuntime.hpp"
#include "GPlatform/Editor/EditorPanels.hpp"
#include "GPlatform/Editor/ApplicationCompositionRoot.hpp"
#include "GPlatform/Editor/WindowsEditorHost.hpp"
#include "GPlatform/Editor/AudioEditorWindow.hpp"
#include "GPlatform/Editor/CreatorStudioWindow.hpp"
#include "GPlatform/Editor/AndroidExportProcessBridge.hpp"
#include "GPlatform/Editor/AndroidPerformanceWindow.hpp"
#include "GPlatform/Editor/WorldEditorWindow.hpp"
#include "GPlatform/Editor/LogViewerWindow.hpp"
#include "GPlatform/Editor/Theme.hpp"
#include "GPlatform/Editor/ThemeRepository.hpp"
#include "GPlatform/Editor/ThemeProfilesDialog.hpp"
#include "GPlatform/Editor/ThemeDesigner.hpp"
#include "GPlatform/Editor/ThemeChangeDispatcher.hpp"
#include "GPlatform/Project/AssetRegistry.hpp"
#include "GPlatform/Project/AssetCooker.hpp"
#include "GPlatform/Project/ProjectExportService.hpp"
#include "GPlatform/Project/AssetPipeline.hpp"
#include "GPlatform/Project/ProjectManager.hpp"
#include "GPlatform/Project/ProjectDocument.hpp"
#include "GPlatform/Project/ProjectRecoveryService.hpp"
#include "GPlatform/Scene/SceneManager.hpp"
#include "GPlatform/Scene/AsyncSceneLoader.hpp"
#include "GPlatform/Input/InputSystem.hpp"
#include "GPlatform/Runtime/Internal/GameRuntime.hpp"
#include "GPlatform/Timeline/TimelineEngine.hpp"
#include "GPlatform/Timeline/TimelinePlaybackRuntime.hpp"
#include "GPlatform/Timeline/TimelineSerializer.hpp"
#include "GPlatform/Audio/TimelineAudioMixer.hpp"

#include <chrono>
#include <exception>
#include <atomic>
#include <thread>
#include <cmath>
#include <cwchar>
#include <iterator>
#include <limits>
#include <optional>
#include <vector>
#include <utility>

#include <Windows.h>
#include <windowsx.h>
#include <algorithm>
#include <array>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>
#include <filesystem>
#include <objbase.h>
#include <iterator>
#include <memory>
#include <string>

#ifndef GPLATFORM_VERSION
#define GPLATFORM_VERSION L"0.1.0"
#endif

namespace
{
    constexpr wchar_t WindowClassName[] = L"GPlatform.Editor.Window";
    constexpr wchar_t WindowTitle[] = L"GPlatform Windows Game Studio";

    enum CommandId
    {
        CommandNewProject = 1001,
        CommandOpenProject,
        CommandSaveProject,
        CommandNewScene,
        CommandOpenScene,
        CommandSaveScene,
        CommandAddEntity,
        CommandDeleteEntity,
        CommandResetLayout = 1010,
        CommandAbout = 1011,
        CommandImportAsset = 1012,
        CommandAudioEditor = 1013,
        CommandUndo = 1014,
        CommandRedo = 1015,
        CommandCreatorStudio = 1016,
        CommandImportFolder = 1017,
        CommandExportProject = 1018,
        CommandCancelExport = 1019,
        CommandPlayGame = 4403,
        CommandStopGame = 4404,
        CommandNewTimeline = 1020,
        CommandOpenTimeline,
        CommandSaveTimeline,
        CommandAddVideoTrack,
        CommandAddAudioTrack,
        CommandAddTimelineClip,
        CommandTimelinePlay,
        CommandTimelinePause,
        CommandTimelineStop,
        CommandShowTimelinePanel,
        CommandTimelineSplitSelected,
        CommandTimelineTrimStartAtPlayhead,
        CommandTimelineTrimEndAtPlayhead,
        CommandTimelineDeleteSelected,
        CommandTimelineUndo,
        CommandTimelineRedo,
        CommandTimelineBlade,
        CommandTimelineInsertEdit,
        CommandTimelineOverwriteEdit,
        CommandTimelineRollTool,
        CommandTimelineSlipTool,
        CommandTimelineSlideTool,
        CommandThemeSettings = 1200,
        CommandThemeReset = 1201,
        CommandWidgetInspector = 1202,
        CommandThemeDesigner = 1203,
        CommandThemeProfiles = 1204,
        CommandLogViewer = 1042,
        CommandWorldEditor = 1043,
        CommandComposeAndroidManifest = 1044,
        CommandGenerateAndroidProject = 1045,
        CommandOpenAndroidProject = 1046,
        CommandCancelAndroidProcess = 1047,
        CommandExtractPackageAndroid = 1048,
        CommandOpenAndroidPerformanceAnalyzer = 1049
    };

    GPlatform::Editor::ApplicationCompositionRoot g_application;
    GPlatform::Core::EngineRuntime g_runtime;
    GPlatform::Project::ProjectManager g_project;
    GPlatform::Project::AssetRegistry g_assets;
    GPlatform::Project::ProjectExportService g_projectExportService;
    GPlatform::Editor::AndroidExportProcess g_androidExportProcess;
    std::atomic_bool g_androidPackageExtractionDone{true};
    std::atomic_bool g_androidPackageExtractionSucceeded{false};
    std::string g_androidPackageExtractionError;
    std::filesystem::path g_androidWorkspaceRoot;
    std::filesystem::path g_androidPackageManifest;
    // Declared after the state it accesses so its destructor joins before that state is destroyed.
    std::jthread g_androidPackageExtractionWorker;
    bool g_exportNotificationPending = false;
    GPlatform::Project::AutoSaveService g_projectAutoSave;
    std::unique_ptr<GPlatform::Project::AssetPipeline> g_assetPipeline;
    GPlatform::Scene::SceneManager g_scenes;
    std::unique_ptr<GPlatform::Scene::AsyncSceneLoader> g_asyncSceneLoader;
    std::uint64_t g_activeSceneLoadRequest = 0;
    GPlatform::Editor::EditorPanels g_panels;
    GPlatform::Input::InputSystem g_input;
    GPlatform::Runtime::GameRuntime g_gameRuntime;
    std::unique_ptr<GPlatform::Timeline::TimelineEngine> g_timeline;
    std::unique_ptr<GPlatform::Audio::TimelineAudioMixer> g_timelineMixer;
    std::unique_ptr<GPlatform::Timeline::TimelinePlaybackRuntime> g_timelinePlayback;
    std::filesystem::path g_timelinePath;
    HWND g_timelineWindow = nullptr;
    HWND g_timelineCanvas = nullptr;
    HWND g_timelineList = nullptr;
    HWND g_timelineStatus = nullptr;
    std::uint64_t g_timelinePanelRevision = (std::numeric_limits<std::uint64_t>::max)();
    GPlatform::Timeline::Tick g_timelineCanvasPlayhead =
        (std::numeric_limits<GPlatform::Timeline::Tick>::min)();
    std::vector<std::string> g_timelineListClipIds;
    std::string g_timelineAssetDragId;
    bool g_timelineAssetDragActive = false;
    std::string g_timelineCanvasSelectedClip;
    std::string g_timelineCanvasSelectedMarker;
    std::vector<std::string> g_timelineCanvasSelectedClips;
    std::vector<GPlatform::Timeline::Clip> g_timelineClipboard;
    GPlatform::Timeline::Tick g_timelineClipboardOrigin = 0;
    bool g_timelineBladeMode = false;
    double g_timelineZoom = 1.0;
    GPlatform::Timeline::Tick g_timelineViewStart = 0;
    int g_timelineVerticalScrollRows = 0;
    enum class TimelineCanvasDragMode { None, Move, TrimLeading, TrimTrailing, Roll, Slip, Slide, Marker };
    enum class TimelineCanvasEditTool { Standard, Roll, Slip, Slide };
    TimelineCanvasEditTool g_timelineCanvasEditTool = TimelineCanvasEditTool::Standard;
    struct TimelineCanvasDrag
    {
        TimelineCanvasDragMode mode = TimelineCanvasDragMode::None;
        std::string clipId;
        std::string sourceTrackId;
        std::string companionClipId;
        std::string markerId;
        GPlatform::Timeline::TimelineMarker originalMarker;
        GPlatform::Timeline::Clip original;
        GPlatform::Timeline::Tick anchorTick = 0;
        int anchorX = 0;
    };
    TimelineCanvasDrag g_timelineCanvasDrag;
    std::chrono::steady_clock::time_point g_lastFrameTime{};
    HWND g_mainWindow = nullptr;
    std::unique_ptr<GPlatform::Editor::ThemeRepository> g_themeRepository;
    ULONGLONG g_lastAutoSaveTick = 0;

    void CancelPendingSceneLoad() noexcept
    {
        if (!g_asyncSceneLoader || g_activeSceneLoadRequest == 0) return;
        (void)g_asyncSceneLoader->Cancel(g_activeSceneLoadRequest);
        (void)g_asyncSceneLoader->Forget(g_activeSceneLoadRequest);
        g_activeSceneLoadRequest = 0;
    }

    std::filesystem::path ChooseFile(HWND owner, bool save, const wchar_t* filter, const wchar_t* extension)
    {
        wchar_t path[MAX_PATH]{};
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = owner;
        dialog.lpstrFilter = filter;
        dialog.lpstrFile = path;
        dialog.nMaxFile = static_cast<DWORD>(std::size(path));
        dialog.lpstrDefExt = extension;
        dialog.Flags = OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
        const BOOL accepted = save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog);
        return accepted ? std::filesystem::path(path) : std::filesystem::path{};
    }


    std::filesystem::path ChooseFolder(HWND owner, const wchar_t* title)
    {
        BROWSEINFOW dialog{};
        dialog.hwndOwner = owner;
        dialog.lpszTitle = title;
        dialog.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
        PIDLIST_ABSOLUTE selected = SHBrowseForFolderW(&dialog);
        if (!selected) return {};
        std::array<wchar_t, MAX_PATH> path{};
        const bool valid = SHGetPathFromIDListW(selected, path.data()) != FALSE;
        CoTaskMemFree(selected);
        return valid ? std::filesystem::path(path.data()) : std::filesystem::path{};
    }

    std::filesystem::path FindGPlatformSourceRoot()
    {
        std::array<wchar_t, 32768> configuredRoot{};
        const DWORD configuredLength = GetEnvironmentVariableW(L"GPLATFORM_ROOT", configuredRoot.data(),
            static_cast<DWORD>(configuredRoot.size()));
        if (configuredLength != 0 && configuredLength < configuredRoot.size())
        {
            const std::filesystem::path configured(configuredRoot.data());
            std::error_code configuredError;
            if (std::filesystem::is_directory(configured, configuredError) && !configuredError) return configured;
        }
        std::array<wchar_t, 32768> executable{};
        const DWORD length = GetModuleFileNameW(nullptr, executable.data(),
            static_cast<DWORD>(executable.size()));
        if (length == 0 || length >= executable.size()) return {};
        auto current = std::filesystem::path(executable.data()).parent_path();
        constexpr wchar_t generator[] =
            L"Levels\\Level_2_Project_Asset_Content_Management\\AssetCooking\\Platforms\\Android\\Exporter\\python\\gplatform_android_exporter.py";
        while (!current.empty())
        {
            std::error_code error;
            if (std::filesystem::is_regular_file(current / generator, error) && !error) return current;
            error.clear();
            if (std::filesystem::is_regular_file(current / L"GPlatform/AndroidExporter/gplatform_android_exporter.py", error) && !error) return current;
            const auto parent = current.parent_path();
            if (parent == current) break;
            current = parent;
        }
        return {};
    }

    std::filesystem::path FindPythonExecutable()
    {
        std::array<wchar_t, 32768> path{};
        const DWORD length = SearchPathW(nullptr, L"python.exe", nullptr,
            static_cast<DWORD>(path.size()), path.data(), nullptr);
        return length != 0 && length < path.size() ? std::filesystem::path(path.data()) : std::filesystem::path{};
    }

    bool CanStartAndroidExportStep(HWND window)
    {
        if (g_androidExportProcess.Poll() == GPlatform::Editor::AndroidExportProcessState::Running)
        {
            MessageBoxW(window, L"An Android export process is already running.", WindowTitle, MB_OK | MB_ICONWARNING);
            return false;
        }
        return true;
    }

    void ReportAndroidExportStart(HWND window, bool started, const std::wstring& error)
    {
        if (!started)
        {
            MessageBoxW(window, error.empty() ? L"Android export process could not be started." : error.c_str(),
                L"GPlatform Android Export", MB_OK | MB_ICONERROR);
            return;
        }
        SetTimer(window, 3, 150, nullptr);
        MessageBoxW(window, L"Android export step started asynchronously. The editor remains responsive; diagnostics are written to the selected workspace.",
            L"GPlatform Android Export", MB_OK | MB_ICONINFORMATION);
    }


    void ExtractProjectPackageForAndroid(HWND window)
    {
        if (!g_androidPackageExtractionDone.load(std::memory_order_acquire))
        {
            MessageBoxW(window, L"Android package extraction is already running.", WindowTitle, MB_OK | MB_ICONWARNING);
            return;
        }
        if (g_androidPackageExtractionWorker.joinable()) g_androidPackageExtractionWorker.join();
        constexpr wchar_t packageFilter[] = L"GPlatform packages (*.gpack)\0*.gpack\0All files (*.*)\0*.*\0\0";
        const auto package = ChooseFile(window, false, packageFilter, L"gpack");
        if (package.empty()) return;
        const auto workspace = ChooseFolder(window, L"Select a fresh Android export workspace");
        if (workspace.empty()) return;
        const auto extractedRoot = workspace / L"assets";
        std::error_code filesystemError;
        const bool outputExists = std::filesystem::exists(extractedRoot, filesystemError);
        if (filesystemError || outputExists)
        {
            MessageBoxW(window, L"The workspace already contains an assets directory. Choose a fresh workspace; existing files are never overwritten by extraction.",
                L"GPlatform Android Export", MB_OK | MB_ICONWARNING);
            return;
        }
        auto genericManifest = package;
        genericManifest += L".manifest.json";
        filesystemError.clear();
        if (!std::filesystem::is_regular_file(genericManifest, filesystemError) || filesystemError)
        {
            MessageBoxW(window, L"The package sidecar manifest was not found. Re-export the project with ProjectExportService before extraction.",
                L"GPlatform Android Export", MB_OK | MB_ICONERROR);
            return;
        }
        g_androidWorkspaceRoot = workspace;
        g_androidPackageManifest = genericManifest;
        g_androidPackageExtractionError.clear();
        g_androidPackageExtractionSucceeded.store(false, std::memory_order_relaxed);
        g_androidPackageExtractionDone.store(false, std::memory_order_release);
        try
        {
            g_androidPackageExtractionWorker = std::jthread([package, extractedRoot, workspace](std::stop_token)
            {
                std::string error;
                bool succeeded = false;
                try
                {
                    succeeded = GPlatform::Project::AssetCooker::ExtractPackage(package, extractedRoot, &error);
                    if (succeeded)
                    {
                        std::error_code directoryError;
                        std::filesystem::create_directories(workspace / L"native", directoryError);
                        if (!directoryError) std::filesystem::create_directories(workspace / L"shaders", directoryError);
                        if (directoryError)
                        {
                            succeeded = false;
                            error = "Could not create native/shader artifact staging directories: " + directoryError.message();
                        }
                    }
                }
                catch (const std::exception& exception)
                {
                    error = exception.what();
                    succeeded = false;
                }
                catch (...)
                {
                    error = "Unknown exception during Android package extraction.";
                    succeeded = false;
                }
                g_androidPackageExtractionError = std::move(error);
                g_androidPackageExtractionSucceeded.store(succeeded, std::memory_order_relaxed);
                g_androidPackageExtractionDone.store(true, std::memory_order_release);
            });
        }
        catch (const std::exception& exception)
        {
            g_androidPackageExtractionError = exception.what();
            g_androidPackageExtractionSucceeded.store(false, std::memory_order_relaxed);
            g_androidPackageExtractionDone.store(true, std::memory_order_release);
            MessageBoxW(window, L"Could not start the Android package extraction worker.", L"GPlatform Android Export", MB_OK | MB_ICONERROR);
            return;
        }
        SetTimer(window, 4, 150, nullptr);
        MessageBoxW(window, L"Package extraction started in the background. The editor remains responsive.",
            L"GPlatform Android Export", MB_OK | MB_ICONINFORMATION);
    }

    void ComposeAndroidExportManifest(HWND window)
    {
        if (!CanStartAndroidExportStep(window)) return;
        if (!g_androidPackageExtractionDone.load(std::memory_order_acquire))
        {
            MessageBoxW(window, L"Wait for package extraction to finish before composing the Android manifest.", WindowTitle, MB_OK | MB_ICONWARNING);
            return;
        }
        constexpr wchar_t jsonFilter[] = L"JSON files (*.json)\0*.json\0All files (*.*)\0*.*\0\0";
        auto projectManifest = g_androidPackageManifest;
        auto workspace = g_androidWorkspaceRoot;
        if (projectManifest.empty() || workspace.empty() || !std::filesystem::is_regular_file(projectManifest))
        {
            projectManifest = ChooseFile(window, false, jsonFilter, L"json");
            if (projectManifest.empty()) return;
            workspace = ChooseFolder(window, L"Select Android export workspace (profile, native, shaders and extracted project)");
            if (workspace.empty()) return;
        }
        const auto profile = ChooseFile(window, false, jsonFilter, L"json");
        if (profile.empty()) return;
        const auto extractedProject = workspace / L"assets";
        if (!std::filesystem::is_directory(extractedProject))
        {
            MessageBoxW(window, L"The workspace has no extracted assets project. Use Extract Project Package for Android first.", WindowTitle, MB_OK | MB_ICONERROR);
            return;
        }

        GPlatform::Editor::AndroidExportRequest request{};
        request.gplatformRoot = FindGPlatformSourceRoot();
        request.pythonExecutable = FindPythonExecutable();
        request.projectExportManifest = projectManifest;
        request.androidProfile = profile;
        request.workspaceRoot = workspace;
        request.extractedProjectRoot = extractedProject;
        if (request.gplatformRoot.empty() || request.pythonExecutable.empty())
        {
            MessageBoxW(window, L"GPlatform source root or Python 3 executable could not be discovered.", WindowTitle, MB_OK | MB_ICONERROR);
            return;
        }
        std::wstring error;
        const bool started = g_androidExportProcess.StartManifestComposition(request, &error);
        ReportAndroidExportStart(window, started, error);
    }

    void GenerateAndroidGradleProject(HWND window)
    {
        if (!CanStartAndroidExportStep(window)) return;
        constexpr wchar_t jsonFilter[] = L"Android export manifest (*.json)\0android-export.json\0JSON files (*.json)\0*.json\0\0";
        const auto manifest = ChooseFile(window, false, jsonFilter, L"json");
        if (manifest.empty()) return;
        if (manifest.filename() != L"android-export.json")
        {
            MessageBoxW(window, L"Select the android-export.json created in the Android export workspace. Its relative asset/native/shader roots must remain unchanged.", WindowTitle, MB_OK | MB_ICONWARNING);
            return;
        }
        const auto output = ChooseFolder(window, L"Select an empty output directory for the generated Android Gradle project");
        if (output.empty()) return;
        GPlatform::Editor::AndroidExportRequest request{};
        request.gplatformRoot = FindGPlatformSourceRoot();
        request.pythonExecutable = FindPythonExecutable();
        request.workspaceRoot = manifest.parent_path();
        request.generatedProject = output;
        if (request.gplatformRoot.empty() || request.pythonExecutable.empty())
        {
            MessageBoxW(window, L"GPlatform source root or Python 3 executable could not be discovered.", WindowTitle, MB_OK | MB_ICONERROR);
            return;
        }
        std::wstring error;
        const bool started = g_androidExportProcess.StartProjectGeneration(request, &error);
        ReportAndroidExportStart(window, started, error);
    }

    void OpenAndroidProjectInStudio(HWND window)
    {
        if (!CanStartAndroidExportStep(window)) return;
        const auto project = ChooseFolder(window, L"Select an existing generated Android Gradle project");
        if (project.empty()) return;
        GPlatform::Editor::AndroidExportRequest request{};
        request.gplatformRoot = FindGPlatformSourceRoot();
        request.pythonExecutable = FindPythonExecutable();
        request.workspaceRoot = project.parent_path();
        request.generatedProject = project;
        if (request.gplatformRoot.empty() || request.pythonExecutable.empty())
        {
            MessageBoxW(window, L"GPlatform source root or Python 3 executable could not be discovered.", WindowTitle, MB_OK | MB_ICONERROR);
            return;
        }
        std::wstring error;
        const bool started = g_androidExportProcess.StartOpenExistingProject(request, &error);
        ReportAndroidExportStart(window, started, error);
    }

    void OpenAndroidPerformanceAnalyzer(HWND window)
    {
        GPlatform::Editor::ShowAndroidPerformanceWindow(window,
            FindGPlatformSourceRoot(), FindPythonExecutable());
    }

    void CancelAndroidExportStep(HWND window)
    {
        if (!g_androidPackageExtractionDone.load(std::memory_order_acquire))
        {
            MessageBoxW(window, L"Package extraction is still running. The current AssetCooker extraction API has no cancellation token; it will finish in the background.", L"GPlatform Android Export", MB_OK | MB_ICONINFORMATION);
            return;
        }
        std::wstring error;
        if (!g_androidExportProcess.Cancel(&error) && !error.empty())
            MessageBoxW(window, error.c_str(), L"GPlatform Android Export", MB_OK | MB_ICONERROR);
        KillTimer(window, 3);
    }

    void RefreshEditor(HWND window)
    {
        auto* scene = g_scenes.GetCurrentScene();
        g_panels.RefreshHierarchy(scene);
        g_panels.SetAssetCatalog(g_assets.GetAssets());
        GPlatform::Editor::SetAudioEditorSelection(scene ? &scene->world : nullptr,
            g_panels.GetSelectedEntity(), g_panels.GetSelectedAudioSourceId(),
            [](GPlatform::Scene::EntityId entity, const std::string& sourceId)
            {
                if (g_panels.SelectAudioSource(g_scenes.GetCurrentScene(), entity, sourceId))
                    RefreshEditor(g_mainWindow);
            });
        if (window) InvalidateRect(window, nullptr, TRUE);
    }

    std::filesystem::path GetExecutableDirectory()
    {
        std::array<wchar_t, 32768> executable{};
        const DWORD length = GetModuleFileNameW(nullptr, executable.data(),
            static_cast<DWORD>(executable.size()));
        if (length == 0 || length >= executable.size()) return {};
        return std::filesystem::path(executable.data()).parent_path();
    }

    std::filesystem::path EnsureDirectory(const std::filesystem::path& directory)
    {
        if (directory.empty()) return {};
        std::error_code error;
        std::filesystem::create_directories(directory, error);
        if (error || !std::filesystem::is_directory(directory, error) || error) return {};
        return directory;
    }

    std::filesystem::path GetPortableConfigDirectory()
    {
        const auto executableDirectory = GetExecutableDirectory();
        if (executableDirectory.empty()) return {};
        const auto configDirectory = executableDirectory / L"Config";
        std::error_code error;
        const bool portableMarker = std::filesystem::is_regular_file(
            configDirectory / L"portable.mode", error);
        if (error || !portableMarker) return {};
        return EnsureDirectory(configDirectory);
    }

    std::filesystem::path GetLocalAppDataGPlatformDirectory()
    {
        std::array<wchar_t, 32768> localAppData{};
        const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData.data(),
            static_cast<DWORD>(localAppData.size()));
        if (length == 0 || length >= localAppData.size()) return {};
        return EnsureDirectory(std::filesystem::path(localAppData.data()) / L"GPlatform");
    }

    std::filesystem::path GetEngineConfigPath()
    {
        const auto portableConfig = GetPortableConfigDirectory();
        if (!portableConfig.empty()) return portableConfig / L"editor.cfg";
        const auto userConfig = GetLocalAppDataGPlatformDirectory();
        return userConfig.empty() ? std::filesystem::path{} : userConfig / L"editor.cfg";
    }

    std::filesystem::path GetThemeRepositoryPath()
    {
        const auto portableConfig = GetPortableConfigDirectory();
        if (!portableConfig.empty()) return EnsureDirectory(portableConfig / L"Themes");
        const auto userConfig = GetLocalAppDataGPlatformDirectory();
        return userConfig.empty() ? std::filesystem::path{} : EnsureDirectory(userConfig / L"Themes");
    }

    std::filesystem::path GetThemeConfigPath()
    {
        if (g_themeRepository)
        {
            const auto activePath = g_themeRepository->ActiveProfilePath();
            if (!activePath.empty()) return activePath;
        }
        const auto portableConfig = GetPortableConfigDirectory();
        if (!portableConfig.empty()) return portableConfig / L"theme.cfg";
        const auto userConfig = GetLocalAppDataGPlatformDirectory();
        return userConfig.empty() ? std::filesystem::path{} : userConfig / L"theme.cfg";
    }

    void UpdateWindowTitle(HWND window);
    bool SaveTimeline(HWND window);
    bool SaveTimelineEditOrRollback(HWND window);

    std::wstring Utf8ToWide(const std::string& value)
    {
        if (value.empty()) return {};
        const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
            value.data(), static_cast<int>(value.size()), nullptr, 0);
        if (count <= 0) return std::wstring(value.begin(), value.end());
        std::wstring result(static_cast<std::size_t>(count), L'\0');
        (void)MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
            value.data(), static_cast<int>(value.size()), result.data(), count);
        return result;
    }

    std::string WideToUtf8(const std::wstring& value)
    {
        if (value.empty()) return {};
        const int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
            value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
        if (count <= 0) return {};
        std::string result(static_cast<std::size_t>(count), '\0');
        (void)WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
            value.data(), static_cast<int>(value.size()), result.data(), count, nullptr, nullptr);
        return result;
    }

    constexpr wchar_t TimelineWindowClassName[] = L"GPlatform.Editor.TimelineWindow";
    constexpr wchar_t TimelineCanvasWindowClassName[] = L"GPlatform.Editor.TimelineCanvas";
    constexpr int TimelineStatusControlId = 7101;
    constexpr int TimelineCanvasControlId = 7102;
    int TimelineLabelWidth() noexcept { return GPlatform::Editor::ThemeManager::Instance().Metrics().timelineLabelWidth; }
    int TimelineRulerHeight() noexcept { return GPlatform::Editor::ThemeManager::Instance().Metrics().timelineRulerHeight; }
    int TimelineTrackRowHeight() noexcept { return GPlatform::Editor::ThemeManager::Instance().Metrics().timelineTrackHeight; }

    GPlatform::Timeline::Tick TimelineDisplayEnd(const GPlatform::Timeline::TimelineState& state)
    {
        auto end = state.duration;
        if (end <= 0)
            for (const auto& clip : state.clips)
                if (const auto clipEnd = clip.TimelineEnd()) end = (std::max)(end, *clipEnd);
        return end > 0 ? end : 60 * GPlatform::Timeline::TicksPerSecond;
    }

    std::pair<GPlatform::Timeline::Tick, GPlatform::Timeline::Tick> TimelineCanvasViewRange(
        const GPlatform::Timeline::TimelineState& state)
    {
        using Tick = GPlatform::Timeline::Tick;
        const Tick baseStart = state.inPoint;
        const Tick baseEnd = state.outPoint > state.inPoint ? state.outPoint : TimelineDisplayEnd(state);
        const Tick total = (std::max)(Tick{1}, baseEnd - baseStart);
        const Tick visible = (std::max)(Tick{1}, static_cast<Tick>(std::llround(
            static_cast<long double>(total) / (std::clamp)(g_timelineZoom, 1.0, 64.0))));
        const Tick maxStart = (std::max)(baseStart, baseEnd - visible);
        g_timelineViewStart = (std::clamp)(g_timelineViewStart, baseStart, maxStart);
        return {g_timelineViewStart, g_timelineViewStart + visible};
    }

    GPlatform::Timeline::Tick TimelineTickAtCanvasX(HWND canvas, int x)
    {
        if (!g_timeline) return 0;
        RECT client{};
        GetClientRect(canvas, &client);
        const int plotWidth = (std::max)(1, static_cast<int>(client.right) - TimelineLabelWidth() - 8);
        const int relativeX = (std::clamp)(x - TimelineLabelWidth(), 0, plotWidth);
        const auto state = g_timeline->Snapshot();
        const auto [viewStart, viewEnd] = TimelineCanvasViewRange(state);
        if (viewEnd <= viewStart) return viewStart;
        const long double ratio = static_cast<long double>(relativeX) / plotWidth;
        const auto raw = viewStart + static_cast<GPlatform::Timeline::Tick>(
            ratio * static_cast<long double>(viewEnd - viewStart));
        const auto frame = state.frameRate.TicksToFrame(raw);
        if (!frame) return raw;
        const auto snapped = state.frameRate.FrameToTicks(*frame).value_or(raw);
        return (std::clamp)(snapped, viewStart, viewEnd);
    }

    std::optional<std::string> TimelineCanvasTrackAtY(
        const GPlatform::Timeline::TimelineState& state, int y)
    {
        const int row = (y - TimelineRulerHeight()) / TimelineTrackRowHeight() + g_timelineVerticalScrollRows;
        if (row < 0) return std::nullopt;
        auto tracks = state.tracks;
        std::stable_sort(tracks.begin(), tracks.end(),
            [](const auto& left, const auto& right) { return left.order < right.order; });
        if (static_cast<std::size_t>(row) >= tracks.size()) return std::nullopt;
        return tracks[static_cast<std::size_t>(row)].id;
    }

    struct TimelineCanvasHit
    {
        const GPlatform::Timeline::Clip* clip = nullptr;
        TimelineCanvasDragMode mode = TimelineCanvasDragMode::None;
    };

    TimelineCanvasHit HitTestTimelineClip(HWND canvas, const GPlatform::Timeline::TimelineState& state,
        int x, int y)
    {
        TimelineCanvasHit hit;
        const auto trackId = TimelineCanvasTrackAtY(state, y);
        if (!trackId) return hit;
        RECT client{};
        GetClientRect(canvas, &client);
        const int plotWidth = (std::max)(1, static_cast<int>(client.right) - TimelineLabelWidth() - 8);
        const auto [viewStart, viewEnd] = TimelineCanvasViewRange(state);
        if (viewEnd <= viewStart) return hit;
        const auto xForTick = [&](GPlatform::Timeline::Tick tick)
        {
            const auto clamped = (std::clamp)(tick, viewStart, viewEnd);
            const long double ratio = static_cast<long double>(clamped - viewStart) /
                static_cast<long double>(viewEnd - viewStart);
            return TimelineLabelWidth() + static_cast<int>(ratio * plotWidth);
        };
        auto orderedTracks = state.tracks;
        std::stable_sort(orderedTracks.begin(), orderedTracks.end(),
            [](const auto& left, const auto& right) { return left.order < right.order; });
        const auto rowTrack = std::find_if(orderedTracks.begin(), orderedTracks.end(),
            [&](const auto& track) { return track.id == *trackId; });
        if (rowTrack == orderedTracks.end()) return hit;
        const int rowTop = TimelineRulerHeight() +
            static_cast<int>(std::distance(orderedTracks.begin(), rowTrack)) * TimelineTrackRowHeight();
        if (y < rowTop + 5 || y >= rowTop + TimelineTrackRowHeight() - 5) return hit;
        for (const auto& clip : state.clips)
        {
            if (clip.trackId != *trackId) continue;
            const auto end = clip.TimelineEnd();
            if (!end) continue;
            const int left = xForTick(clip.timelineStart);
            const int right = xForTick(*end);
            if (x < left || x > right) continue;
            hit.clip = &clip;
            if (x - left <= 7) hit.mode = TimelineCanvasDragMode::TrimLeading;
            else if (right - x <= 7) hit.mode = TimelineCanvasDragMode::TrimTrailing;
            else hit.mode = TimelineCanvasDragMode::Move;
            return hit;
        }
        return hit;
    }

    void SelectTimelineClipListItem(const std::string& clipId)
    {
        if (!g_timelineList || clipId.empty()) return;
        const LRESULT count = SendMessageW(g_timelineList, LB_GETCOUNT, 0, 0);
        for (LRESULT row = 0; row < count; ++row)
        {
            const LRESULT itemData = SendMessageW(g_timelineList, LB_GETITEMDATA,
                static_cast<WPARAM>(row), 0);
            if (itemData >= 0 && static_cast<std::size_t>(itemData) < g_timelineListClipIds.size() &&
                g_timelineListClipIds[static_cast<std::size_t>(itemData)] == clipId)
            {
                (void)SendMessageW(g_timelineList, LB_SETCURSEL, static_cast<WPARAM>(row), 0);
                return;
            }
        }
    }

    void SeekTimelineCanvas(HWND canvas, int x)
    {
        if (!g_timeline) return;
        const auto position = TimelineTickAtCanvasX(canvas, x);
        if (g_timelinePlayback)
        {
            if (g_timelinePlayback->Seek(position))
                (void)g_timelinePlayback->Update();
        }
        else
        {
            (void)g_timeline->SetPlaybackPosition(position);
        }
        InvalidateRect(canvas, nullptr, FALSE);
    }

    void DrawTimelineCanvas(HWND canvas, HDC dc)
    {
        const auto& palette = GPlatform::Editor::ThemeManager::Instance().Palette();
        RECT client{};
        GetClientRect(canvas, &client);
        HBRUSH canvasBrush = CreateSolidBrush(palette.timelineBackground);
        if (canvasBrush)
        {
            FillRect(dc, &client, canvasBrush);
            DeleteObject(canvasBrush);
        }
        SetBkMode(dc, TRANSPARENT);

        if (!g_timeline)
        {
            const wchar_t* message = L"Create or open a project Timeline to begin.";
            TextOutW(dc, 12, 12, message, static_cast<int>(wcslen(message)));
            return;
        }

        const auto state = g_timeline->Snapshot();
        const auto [viewStart, viewEnd] = TimelineCanvasViewRange(state);
        const int plotWidth = (std::max)(1, static_cast<int>(client.right) - TimelineLabelWidth() - 8);
        const int rowCount = static_cast<int>(state.tracks.size());
        const int firstVisibleTrack = (std::clamp)(g_timelineVerticalScrollRows, 0, (std::max)(0, rowCount - 1));
        const int visibleTrackCount = (std::min)(rowCount - firstVisibleTrack,
            (std::max)(0, (static_cast<int>(client.bottom) - TimelineRulerHeight()) / TimelineTrackRowHeight() + 1));
        const auto xForTick = [&](GPlatform::Timeline::Tick tick)
        {
            const auto clamped = (std::clamp)(tick, viewStart, viewEnd);
            const double ratio = static_cast<double>(clamped - viewStart) /
                static_cast<double>((std::max)(GPlatform::Timeline::Tick{1}, viewEnd - viewStart));
            return TimelineLabelWidth() + static_cast<int>(ratio * plotWidth);
        };

        HBRUSH headerBrush = CreateSolidBrush(palette.panelHeader);
        RECT header{0, 0, client.right, TimelineRulerHeight()};
        FillRect(dc, &header, headerBrush);
        DeleteObject(headerBrush);

        const double viewSeconds = static_cast<double>(viewEnd - viewStart) /
            static_cast<double>(GPlatform::Timeline::TicksPerSecond);
        const int tickSeconds = (std::max)(1, static_cast<int>(std::ceil(viewSeconds / 12.0)));
        HPEN gridPen = CreatePen(PS_SOLID, 1, palette.timelineGrid);
        const auto oldPen = SelectObject(dc, gridPen);
        for (int second = 0; second <= static_cast<int>(std::ceil(viewSeconds)); second += tickSeconds)
        {
            const auto tick = viewStart + static_cast<GPlatform::Timeline::Tick>(second) *
                GPlatform::Timeline::TicksPerSecond;
            const int x = xForTick(tick);
            MoveToEx(dc, x, TimelineRulerHeight(), nullptr);
            LineTo(dc, x, client.bottom);
            const auto label = std::to_wstring(
                static_cast<double>(tick) / GPlatform::Timeline::TicksPerSecond) + L"s";
            TextOutW(dc, x + 3, 7, label.c_str(), static_cast<int>(label.size()));
        }

        auto tracks = state.tracks;
        std::stable_sort(tracks.begin(), tracks.end(),
            [](const auto& left, const auto& right) { return left.order < right.order; });
        for (int row = 0; row < visibleTrackCount; ++row)
        {
            const auto& track = tracks[static_cast<std::size_t>(firstVisibleTrack + row)];
            const int y = TimelineRulerHeight() + row * TimelineTrackRowHeight();
            RECT labelRect{0, y, TimelineLabelWidth() - 2, y + TimelineTrackRowHeight() - 1};
            HBRUSH labelBrush = CreateSolidBrush(palette.panelBackground);
            FillRect(dc, &labelRect, labelBrush);
            DeleteObject(labelBrush);

            const auto trackLabel = Utf8ToWide(track.name);
            RECT trackTextRect{8, y + 4, TimelineLabelWidth() - 8, y + TimelineTrackRowHeight() - 4};
            SetTextColor(dc, palette.textPrimary);
            DrawTextW(dc, trackLabel.c_str(), -1, &trackTextRect,
                DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

            HPEN separator = CreatePen(PS_SOLID, 1, palette.border);
            const auto previousPen = SelectObject(dc, separator);
            MoveToEx(dc, 0, y + TimelineTrackRowHeight() - 1, nullptr);
            LineTo(dc, client.right, y + TimelineTrackRowHeight() - 1);
            SelectObject(dc, previousPen);
            DeleteObject(separator);

            // Region markers are rendered as editable timeline overlays behind clips.
            for (const auto& marker : state.markers)
            {
                if (marker.duration <= 0) continue;
                const auto markerEnd = marker.position + marker.duration;
                if (markerEnd <= viewStart || marker.position >= viewEnd) continue;
                const int regionLeft = xForTick(marker.position);
                const int regionRight = (std::max)(regionLeft + 2, xForTick(markerEnd));
                const bool selectedRegion = marker.id == g_timelineCanvasSelectedMarker;
                RECT regionRect{regionLeft, y + 2, (std::min)(regionRight, static_cast<int>(client.right) - 2),
                    y + TimelineTrackRowHeight() - 2};
                HBRUSH regionBrush = CreateSolidBrush(selectedRegion
                    ? palette.selectionBackground : palette.panelHeader);
                FillRect(dc, &regionRect, regionBrush);
                DeleteObject(regionBrush);
                HPEN regionPen = CreatePen(PS_SOLID, selectedRegion ? 2 : 1,
                    selectedRegion ? palette.accent : palette.border);
                const auto previousRegionPen = SelectObject(dc, regionPen);
                const auto previousRegionBrush = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
                Rectangle(dc, regionRect.left, regionRect.top, regionRect.right, regionRect.bottom);
                SelectObject(dc, previousRegionBrush);
                SelectObject(dc, previousRegionPen);
                DeleteObject(regionPen);
                SetTextColor(dc, palette.textPrimary);
                RECT regionText{regionRect.left + 4, regionRect.top, regionRect.right - 3, regionRect.bottom};
                const auto regionLabel = Utf8ToWide(marker.name);
                DrawTextW(dc, regionLabel.c_str(), -1, &regionText,
                    DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
            }

            for (const auto& clip : state.clips)
            {
                if (clip.trackId != track.id) continue;
                const auto clipEnd = clip.TimelineEnd();
                if (!clipEnd || *clipEnd <= viewStart || clip.timelineStart >= viewEnd) continue;
                const int left = xForTick(clip.timelineStart);
                const int right = (std::max)(left + 8, xForTick(*clipEnd));
                RECT clipRect{left + 1, y + 5, (std::min)(right - 1, static_cast<int>(client.right) - 2),
                    y + TimelineTrackRowHeight() - 5};
                const bool selected = std::find(g_timelineCanvasSelectedClips.begin(),
                    g_timelineCanvasSelectedClips.end(), clip.id) != g_timelineCanvasSelectedClips.end() ||
                    clip.id == g_timelineCanvasSelectedClip;
                const COLORREF color = track.type == GPlatform::Timeline::TrackType::Audio
                    ? palette.audioClip : palette.videoClip;
                HBRUSH clipBrush = CreateSolidBrush(color);
                FillRect(dc, &clipRect, clipBrush);
                DeleteObject(clipBrush);
                if (selected)
                {
                    HPEN selectionPen = CreatePen(PS_SOLID, 2, palette.accent);
                    const auto previous = SelectObject(dc, selectionPen);
                    const auto oldBrush = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
                    Rectangle(dc, clipRect.left, clipRect.top, clipRect.right, clipRect.bottom);
                    SelectObject(dc, oldBrush);
                    SelectObject(dc, previous);
                    DeleteObject(selectionPen);
                }
                // Visible trim handles are interactive hit targets at both clip edges.
                HBRUSH handleBrush = CreateSolidBrush(palette.textSecondary);
                RECT leftHandle{clipRect.left, clipRect.top, (std::min)(clipRect.left + 4, clipRect.right), clipRect.bottom};
                RECT rightHandle{(std::max)(clipRect.left, clipRect.right - 4), clipRect.top, clipRect.right, clipRect.bottom};
                FillRect(dc, &leftHandle, handleBrush);
                FillRect(dc, &rightHandle, handleBrush);
                DeleteObject(handleBrush);
                SetTextColor(dc, palette.selectionText);
                RECT clipTextRect{clipRect.left + 5, clipRect.top, clipRect.right - 3, clipRect.bottom};
                const auto clipLabel = Utf8ToWide(clip.assetId);
                DrawTextW(dc, clipLabel.c_str(), -1, &clipTextRect,
                    DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
            }
        }

        // Point markers are rendered as timeline-wide guides; labels remain in the ruler.
        for (const auto& marker : state.markers)
        {
            if (marker.duration != 0 || marker.position < viewStart || marker.position > viewEnd) continue;
            const int markerX = xForTick(marker.position);
            const bool selectedMarker = marker.id == g_timelineCanvasSelectedMarker;
            HPEN markerPen = CreatePen(PS_SOLID, selectedMarker ? 3 : 1,
                selectedMarker ? palette.accent : palette.warning);
            const auto previous = SelectObject(dc, markerPen);
            MoveToEx(dc, markerX, 0, nullptr);
            LineTo(dc, markerX, client.bottom);
            SelectObject(dc, previous);
            DeleteObject(markerPen);
            SetTextColor(dc, palette.textPrimary);
            const auto label = Utf8ToWide(marker.name);
            TextOutW(dc, markerX + 3, 22, label.c_str(), static_cast<int>(label.size()));
        }

        const auto playhead = g_timelinePlayback
            ? g_timelinePlayback->Snapshot().position : state.playhead;
        HPEN playheadPen = CreatePen(PS_SOLID, 2, palette.error);
        SelectObject(dc, playheadPen);
        const int playheadX = xForTick(playhead);
        MoveToEx(dc, playheadX, 0, nullptr);
        LineTo(dc, playheadX, client.bottom);
        SelectObject(dc, oldPen);
        DeleteObject(playheadPen);
        SelectObject(dc, oldPen);
        DeleteObject(gridPen);

        if (rowCount == 0)
        {
            const wchar_t* message = L"Add a video or audio track from the Timeline panel.";
            TextOutW(dc, TimelineLabelWidth() + 12, TimelineRulerHeight() + 12,
                message, static_cast<int>(wcslen(message)));
        }
    }

    void RefreshTimelinePanel();

    LRESULT CALLBACK TimelineCanvasWindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        switch (message)
        {
        case WM_KEYDOWN:
        {
            if (!g_timeline) break;
            if (wParam == VK_DELETE && !g_timelineCanvasSelectedMarker.empty())
            {
                if (g_timeline->RemoveMarker(g_timelineCanvasSelectedMarker))
                {
                    g_timelineCanvasSelectedMarker.clear();
                    (void)SaveTimeline(g_mainWindow);
                    g_timelinePanelRevision = (std::numeric_limits<std::uint64_t>::max)();
                    InvalidateRect(window, nullptr, FALSE);
                }
                return 0;
            }
            if ((GetKeyState(VK_CONTROL) & 0x8000) == 0) break;
            if (wParam == 'M')
            {
                const auto state = g_timeline->Snapshot();
                const bool makeRegion = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                const auto position = g_timelinePlayback
                    ? g_timelinePlayback->Snapshot().position : state.playhead;
                std::optional<std::string> marker;
                if (makeRegion)
                {
                    if (state.outPoint > state.inPoint)
                        marker = g_timeline->AddMarker(state.inPoint, "Region", state.outPoint - state.inPoint);
                }
                else if ((GetKeyState(VK_MENU) & 0x8000) != 0)
                {
                    const auto nearest = std::min_element(state.markers.begin(), state.markers.end(),
                        [&](const auto& left, const auto& right)
                        {
                            const auto distance = [&](const auto& item)
                                { return item.position > position ? item.position - position : position - item.position; };
                            return distance(left) < distance(right);
                        });
                    RECT client{}; GetClientRect(window, &client);
                    const auto [viewStart, viewEnd] = TimelineCanvasViewRange(state);
                    const auto plotWidth = (std::max)(1, static_cast<int>(client.right) - TimelineLabelWidth() - 8);
                    const auto hitTolerance = (std::max)(GPlatform::Timeline::Tick{1},
                        static_cast<GPlatform::Timeline::Tick>(static_cast<long double>(viewEnd - viewStart) * 8.0L / plotWidth));
                    if (nearest != state.markers.end())
                    {
                        const auto distance = nearest->position > position
                            ? nearest->position - position : position - nearest->position;
                        if (distance <= hitTolerance)
                            marker = g_timeline->RemoveMarker(nearest->id)
                                ? std::optional<std::string>(nearest->id) : std::nullopt;
                    }
                }
                else marker = g_timeline->AddMarker(position, "Marker");
                if (marker)
                {
                    (void)SaveTimeline(g_mainWindow);
                    InvalidateRect(window, nullptr, FALSE);
                }
                return 0;
            }
            if (wParam == 'C')
            {
                const auto state = g_timeline->Snapshot();
                auto ids = g_timelineCanvasSelectedClips;
                if (ids.empty() && !g_timelineCanvasSelectedClip.empty())
                    ids.push_back(g_timelineCanvasSelectedClip);
                g_timelineClipboard.clear();
                bool first = true;
                for (const auto& id : ids)
                {
                    const auto found = std::find_if(state.clips.begin(), state.clips.end(),
                        [&](const auto& clip) { return clip.id == id; });
                    if (found == state.clips.end()) { g_timelineClipboard.clear(); break; }
                    if (first)
                    {
                        g_timelineClipboardOrigin = found->timelineStart;
                        first = false;
                    }
                    else g_timelineClipboardOrigin = (std::min)(g_timelineClipboardOrigin, found->timelineStart);
                    g_timelineClipboard.push_back(*found);
                }
                return 0;
            }
            if (wParam == 'V' && !g_timelineClipboard.empty())
            {
                const auto state = g_timeline->Snapshot();
                const auto pasted = g_timeline->PasteClips(g_timelineClipboard,
                    g_timelineClipboardOrigin, state.playhead);
                if (pasted)
                {
                    g_timelineCanvasSelectedClips = *pasted;
                    g_timelineCanvasSelectedClip = pasted->front();
                    (void)SaveTimeline(g_mainWindow);
                    g_timelinePanelRevision = (std::numeric_limits<std::uint64_t>::max)();
                    InvalidateRect(window, nullptr, FALSE);
                }
                return 0;
            }
            if (wParam == 'Z' && g_timeline->Undo())
            {
                (void)SaveTimeline(g_mainWindow);
                RefreshTimelinePanel();
                return 0;
            }
            if (wParam == 'Y' && g_timeline->Redo())
            {
                (void)SaveTimeline(g_mainWindow);
                RefreshTimelinePanel();
                return 0;
            }
            break;
        }
        case WM_PAINT:
        {
            PAINTSTRUCT paint{};
            HDC dc = BeginPaint(window, &paint);
            DrawTimelineCanvas(window, dc);
            EndPaint(window, &paint);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEWHEEL:
        {
            if (!g_timeline) return 0;
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            POINT cursor{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(window, &cursor);
            if ((GET_KEYSTATE_WPARAM(wParam) & MK_CONTROL) != 0)
            {
                const int x = cursor.x;
                const auto anchor = TimelineTickAtCanvasX(window, x);
                const double factor = std::pow(1.2, static_cast<double>(delta) / WHEEL_DELTA);
                g_timelineZoom = (std::clamp)(g_timelineZoom * factor, 1.0, 64.0);
                RECT client{}; GetClientRect(window, &client);
                const int width = (std::max)(1, static_cast<int>(client.right) - TimelineLabelWidth() - 8);
                const int relative = (std::clamp)(x - TimelineLabelWidth(), 0, width);
                const auto state = g_timeline->Snapshot();
                using Tick = GPlatform::Timeline::Tick;
                const Tick total = (std::max)(Tick{1}, (state.outPoint > state.inPoint ? state.outPoint : TimelineDisplayEnd(state)) - state.inPoint);
                const Tick span = (std::max)(Tick{1}, static_cast<Tick>(std::llround(static_cast<long double>(total) / g_timelineZoom)));
                const Tick offset = static_cast<Tick>(static_cast<long double>(span) * relative / width);
                g_timelineViewStart = (std::max)(state.inPoint, anchor - offset);
            }
            else if ((GET_KEYSTATE_WPARAM(wParam) & MK_SHIFT) != 0)
            {
                const auto state = g_timeline->Snapshot();
                const auto [start, end] = TimelineCanvasViewRange(state);
                const auto step = (std::max)(GPlatform::Timeline::Tick{1}, (end - start) / 10);
                g_timelineViewStart = (std::max)(state.inPoint, g_timelineViewStart -
                    static_cast<GPlatform::Timeline::Tick>(delta / WHEEL_DELTA) * step);
            }
            else
            {
                RECT client{}; GetClientRect(window, &client);
                const int rowCount = static_cast<int>(g_timeline->Snapshot().tracks.size());
                const int visible = (std::max)(1, (static_cast<int>(client.bottom) - TimelineRulerHeight()) / TimelineTrackRowHeight());
                g_timelineVerticalScrollRows = (std::clamp)(g_timelineVerticalScrollRows - delta / WHEEL_DELTA,
                    0, (std::max)(0, rowCount - visible));
            }
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        case WM_LBUTTONDOWN:
        {
            SetFocus(window);
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);
            if (!g_timeline || y < TimelineRulerHeight())
            {
                SeekTimelineCanvas(window, x);
                return 0;
            }
            const auto state = g_timeline->Snapshot();
            RECT markerClient{};
            GetClientRect(window, &markerClient);
            const auto [markerViewStart, markerViewEnd] = TimelineCanvasViewRange(state);
            const int markerPlotWidth = (std::max)(1, static_cast<int>(markerClient.right) - TimelineLabelWidth() - 8);
            const auto markerX = [&](GPlatform::Timeline::Tick tick)
            {
                const auto clamped = (std::clamp)(tick, markerViewStart, markerViewEnd);
                const long double ratio = static_cast<long double>(clamped - markerViewStart) /
                    static_cast<long double>((std::max)(GPlatform::Timeline::Tick{1}, markerViewEnd - markerViewStart));
                return TimelineLabelWidth() + static_cast<int>(ratio * markerPlotWidth);
            };
            const auto markerHit = std::find_if(state.markers.begin(), state.markers.end(),
                [&](const auto& marker)
                {
                    if (marker.duration == 0)
                        return marker.position >= markerViewStart && marker.position <= markerViewEnd &&
                            std::abs(markerX(marker.position) - x) <= 8;
                    const auto markerEnd = marker.position + marker.duration;
                    return y >= TimelineRulerHeight() && markerEnd >= markerViewStart &&
                        marker.position <= markerViewEnd && x >= markerX(marker.position) &&
                        x <= markerX(markerEnd);
                });
            if (markerHit != state.markers.end())
            {
                g_timelineCanvasSelectedMarker = markerHit->id;
                g_timelineCanvasSelectedClip.clear();
                g_timelineCanvasSelectedClips.clear();
                g_timelineCanvasDrag = {};
                g_timelineCanvasDrag.mode = TimelineCanvasDragMode::Marker;
                g_timelineCanvasDrag.markerId = markerHit->id;
                g_timelineCanvasDrag.originalMarker = *markerHit;
                g_timelineCanvasDrag.anchorTick = TimelineTickAtCanvasX(window, x);
                g_timelineCanvasDrag.anchorX = x;
                SetCapture(window);
                InvalidateRect(window, nullptr, FALSE);
                return 0;
            }
            g_timelineCanvasSelectedMarker.clear();
            const auto hit = HitTestTimelineClip(window, state, x, y);
            if (hit.clip)
            {
                const bool extendSelection = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                if (!extendSelection)
                    g_timelineCanvasSelectedClips.clear();
                const auto selected = std::find(g_timelineCanvasSelectedClips.begin(),
                    g_timelineCanvasSelectedClips.end(), hit.clip->id);
                if (extendSelection && selected != g_timelineCanvasSelectedClips.end())
                    g_timelineCanvasSelectedClips.erase(selected);
                else if (selected == g_timelineCanvasSelectedClips.end())
                    g_timelineCanvasSelectedClips.push_back(hit.clip->id);
                const bool clickedClipSelected = std::find(g_timelineCanvasSelectedClips.begin(),
                    g_timelineCanvasSelectedClips.end(), hit.clip->id) != g_timelineCanvasSelectedClips.end();
                g_timelineCanvasSelectedClip = clickedClipSelected
                    ? hit.clip->id
                    : (g_timelineCanvasSelectedClips.empty() ? std::string{} : g_timelineCanvasSelectedClips.back());
                SelectTimelineClipListItem(g_timelineCanvasSelectedClip);
                if (g_timelineBladeMode)
                {
                    const auto splitAt = TimelineTickAtCanvasX(window, x);
                    const auto rightClip = g_timeline->SplitClip(hit.clip->id, splitAt);
                    if (rightClip)
                    {
                        g_timelineBladeMode = false;
                        if (SaveTimelineEditOrRollback(g_mainWindow))
                        {
                            g_timelineCanvasSelectedClip = *rightClip;
                            g_timelineCanvasSelectedClips = {*rightClip};
                            SelectTimelineClipListItem(*rightClip);
                        }
                    }
                    InvalidateRect(window, nullptr, FALSE);
                    return 0;
                }
                g_timelineCanvasDrag.mode = hit.mode;
                g_timelineCanvasDrag.clipId = hit.clip->id;
                g_timelineCanvasDrag.sourceTrackId = hit.clip->trackId;
                g_timelineCanvasDrag.companionClipId.clear();
                g_timelineCanvasDrag.original = *hit.clip;
                if (g_timelineCanvasEditTool == TimelineCanvasEditTool::Slip)
                    g_timelineCanvasDrag.mode = TimelineCanvasDragMode::Slip;
                else if (g_timelineCanvasEditTool == TimelineCanvasEditTool::Slide)
                    g_timelineCanvasDrag.mode = TimelineCanvasDragMode::Slide;
                else if (g_timelineCanvasEditTool == TimelineCanvasEditTool::Roll)
                {
                    const auto leftEnd = hit.clip->TimelineEnd();
                    if (!leftEnd || hit.mode != TimelineCanvasDragMode::TrimTrailing)
                    {
                        g_timelineCanvasDrag = {};
                        InvalidateRect(window, nullptr, FALSE);
                        return 0;
                    }
                    const auto right = std::find_if(state.clips.begin(), state.clips.end(),
                        [&](const auto& candidate)
                        { return candidate.trackId == hit.clip->trackId && candidate.timelineStart == *leftEnd; });
                    if (right == state.clips.end())
                    {
                        g_timelineCanvasDrag = {};
                        InvalidateRect(window, nullptr, FALSE);
                        return 0;
                    }
                    g_timelineCanvasDrag.mode = TimelineCanvasDragMode::Roll;
                    g_timelineCanvasDrag.companionClipId = right->id;
                }
                g_timelineCanvasDrag.anchorTick = TimelineTickAtCanvasX(window, x);
                g_timelineCanvasDrag.anchorX = x;
                SetCapture(window);
            }
            else
            {
                g_timelineCanvasSelectedClip.clear();
                g_timelineCanvasSelectedClips.clear();
                SeekTimelineCanvas(window, x);
            }
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (GetCapture() == window && g_timelineCanvasDrag.mode != TimelineCanvasDragMode::None)
            {
                SetCursor(LoadCursorW(nullptr,
                    (g_timelineCanvasDrag.mode == TimelineCanvasDragMode::Move ||
                     g_timelineCanvasDrag.mode == TimelineCanvasDragMode::Slide ||
                     g_timelineCanvasDrag.mode == TimelineCanvasDragMode::Marker) ? IDC_SIZEALL : IDC_SIZEWE));
            }
            else if (g_timelineBladeMode) SetCursor(LoadCursorW(nullptr, IDC_CROSS));
            return 0;
        case WM_LBUTTONUP:
        {
            if (GetCapture() != window || g_timelineCanvasDrag.mode == TimelineCanvasDragMode::None)
            {
                SeekTimelineCanvas(window, GET_X_LPARAM(lParam));
                return 0;
            }
            const auto drag = g_timelineCanvasDrag;
            g_timelineCanvasDrag = {};
            ReleaseCapture();
            if (!g_timeline) return 0;
            const int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            const auto state = g_timeline->Snapshot();
            const auto targetTrack = TimelineCanvasTrackAtY(state, y);
            const auto targetTick = TimelineTickAtCanvasX(window, x);
            auto delta = targetTick - drag.anchorTick;
            bool changed = false;
            if (drag.mode == TimelineCanvasDragMode::Roll)
                changed = g_timeline->RollEdit(drag.clipId, drag.companionClipId, delta);
            else if (drag.mode == TimelineCanvasDragMode::Slip)
            {
                const long double sourceDelta = static_cast<long double>(delta) * drag.original.playbackRate;
                if (std::isfinite(sourceDelta) && sourceDelta >= static_cast<long double>((std::numeric_limits<GPlatform::Timeline::Tick>::min)()) &&
                    sourceDelta <= static_cast<long double>((std::numeric_limits<GPlatform::Timeline::Tick>::max)()))
                    changed = g_timeline->SlipClip(drag.clipId, static_cast<GPlatform::Timeline::Tick>(std::llround(sourceDelta)));
            }
            else if (drag.mode == TimelineCanvasDragMode::Slide)
                changed = g_timeline->SlideClip(drag.clipId, delta);
            else if (drag.mode == TimelineCanvasDragMode::Marker)
            {
                const long double requested = static_cast<long double>(drag.originalMarker.position) + delta;
                if (std::isfinite(requested) && requested >= 0.0L &&
                    requested <= static_cast<long double>((std::numeric_limits<GPlatform::Timeline::Tick>::max)()))
                {
                    auto newPosition = static_cast<GPlatform::Timeline::Tick>(std::llround(requested));
                    if (const auto frame = state.frameRate.TicksToFrame(newPosition))
                        newPosition = state.frameRate.FrameToTicks(*frame).value_or(newPosition);
                    changed = g_timeline->UpdateMarker(drag.markerId, newPosition,
                        drag.originalMarker.name, drag.originalMarker.duration);
                }
            }
            else if (drag.mode == TimelineCanvasDragMode::Move && targetTrack)
            {
                using Tick = GPlatform::Timeline::Tick;
                std::vector<std::string> movingIds;
                if (std::find(g_timelineCanvasSelectedClips.begin(),
                    g_timelineCanvasSelectedClips.end(), drag.clipId) != g_timelineCanvasSelectedClips.end())
                    movingIds = g_timelineCanvasSelectedClips;
                else
                    movingIds.push_back(drag.clipId);
                const auto snapTolerance = state.frameRate.FrameToTicks(2).value_or(666666);
                if (const auto snapped = g_timeline->SnapMoveDelta(movingIds, delta, snapTolerance))
                    delta = *snapped;
                const auto maximum = (std::numeric_limits<Tick>::max)();
                if ((delta >= 0 && drag.original.timelineStart <= maximum - delta) ||
                    (delta < 0 && drag.original.timelineStart >= -delta))
                {
                    const Tick newStart = drag.original.timelineStart + delta;
                    if (g_timelineCanvasSelectedClips.size() > 1)
                    {
                        const auto sourceTrack = std::find_if(state.tracks.begin(), state.tracks.end(),
                            [&](const auto& track) { return track.id == drag.sourceTrackId; });
                        const auto destinationTrack = std::find_if(state.tracks.begin(), state.tracks.end(),
                            [&](const auto& track) { return track.id == *targetTrack; });
                        if (sourceTrack != state.tracks.end() && destinationTrack != state.tracks.end())
                            changed = g_timeline->MoveClips(g_timelineCanvasSelectedClips, delta,
                                static_cast<std::int32_t>(destinationTrack->order) -
                                static_cast<std::int32_t>(sourceTrack->order));
                    }
                    else changed = g_timeline->MoveClip(drag.clipId, *targetTrack, newStart);
                }
            }
            else if (drag.mode == TimelineCanvasDragMode::TrimLeading && delta > 0)
            {
                const long double sourceDelta = static_cast<long double>(delta) * drag.original.playbackRate;
                if (std::isfinite(sourceDelta) && sourceDelta <=
                    static_cast<long double>(drag.original.sourceOut - drag.original.sourceIn - 1))
                {
                    const auto sourceIn = drag.original.sourceIn +
                        static_cast<GPlatform::Timeline::Tick>(std::llround(sourceDelta));
                    if (sourceIn > drag.original.sourceIn &&
                        sourceIn < drag.original.sourceOut &&
                        delta <= (std::numeric_limits<GPlatform::Timeline::Tick>::max)() -
                            drag.original.timelineStart)
                    {
                        const auto newStart = drag.original.timelineStart + delta;
                        changed = g_timeline->TrimClip(drag.clipId, sourceIn,
                            drag.original.sourceOut, newStart);
                    }
                }
            }
            else if (drag.mode == TimelineCanvasDragMode::TrimTrailing && delta < 0)
            {
                const long double sourceDelta = static_cast<long double>(delta) * drag.original.playbackRate;
                if (std::isfinite(sourceDelta) &&
                    -sourceDelta < static_cast<long double>(drag.original.sourceOut - drag.original.sourceIn - 1))
                {
                    const auto sourceOut = drag.original.sourceOut +
                        static_cast<GPlatform::Timeline::Tick>(std::llround(sourceDelta));
                    if (sourceOut > drag.original.sourceIn && sourceOut < drag.original.sourceOut)
                        changed = g_timeline->TrimClip(drag.clipId, drag.original.sourceIn,
                            sourceOut, drag.original.timelineStart);
                }
            }
            if (changed)
            {
                (void)SaveTimeline(g_mainWindow);
                g_timelinePanelRevision = (std::numeric_limits<std::uint64_t>::max)();
            }
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        case WM_RBUTTONDOWN:
        {
            if (!g_timeline) return 0;
            const auto state = g_timeline->Snapshot();
            const auto hit = HitTestTimelineClip(window, state,
                GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            if (hit.clip)
            {
                g_timelineCanvasSelectedClip = hit.clip->id;
                g_timelineCanvasSelectedClips.assign(1, hit.clip->id);
                SelectTimelineClipListItem(g_timelineCanvasSelectedClip);
                InvalidateRect(window, nullptr, FALSE);
                HMENU menu = CreatePopupMenu();
                if (menu)
                {
                    AppendMenuW(menu, MF_STRING, CommandTimelineSplitSelected, L"Blade at Playhead");
                    AppendMenuW(menu, MF_STRING, CommandTimelineTrimStartAtPlayhead, L"Ripple Trim Start at Playhead");
                    AppendMenuW(menu, MF_STRING, CommandTimelineTrimEndAtPlayhead, L"Ripple Trim End at Playhead");
                    AppendMenuW(menu, MF_STRING, CommandTimelineDeleteSelected, L"Ripple Delete Clip");
                    POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                    ClientToScreen(window, &point);
                    const auto command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                        point.x, point.y, 0, window, nullptr);
                    DestroyMenu(menu);
                    if (command != 0 && g_mainWindow)
                        SendMessageW(g_mainWindow, WM_COMMAND, command, 0);
                }
            }
            return 0;
        }
        case WM_CAPTURECHANGED:
            g_timelineCanvasDrag = {};
            return 0;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }

    LRESULT CALLBACK TimelineWindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        switch (message)
        {
        case WM_ERASEBKGND:
        {
            RECT client{};
            GetClientRect(window, &client);
            FillRect(reinterpret_cast<HDC>(wParam), &client,
                GPlatform::Editor::ThemeManager::Instance().WindowBrush());
            return TRUE;
        }
        case WM_CREATE:
        {
            const auto instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(window, GWLP_HINSTANCE));
            g_timelineStatus = CreateWindowExW(0, L"STATIC", L"Stopped | Frame 0",
                WS_CHILD | WS_VISIBLE | SS_LEFT, 12, 10, 680, 22, window,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(TimelineStatusControlId)), instance, nullptr);
            g_timelineCanvas = CreateWindowExW(WS_EX_CLIENTEDGE, TimelineCanvasWindowClassName, L"",
                WS_CHILD | WS_VISIBLE, 12, 42, 680, 300, window,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(TimelineCanvasControlId)), instance, nullptr);
            const struct { int id; const wchar_t* text; int x; int width; } buttons[] = {
                {CommandTimelinePlay, L"Play", 12, 62},
                {CommandTimelinePause, L"Pause", 80, 62},
                {CommandTimelineStop, L"Stop", 148, 62},
                {CommandAddVideoTrack, L"+ Video", 218, 78},
                {CommandAddAudioTrack, L"+ Audio", 302, 78},
                {CommandAddTimelineClip, L"+ Media", 386, 82},
                {CommandTimelineBlade, L"Blade", 474, 72},
                {CommandSaveTimeline, L"Save", 552, 72},
                {CommandTimelineRollTool, L"Roll", 630, 58},
                {CommandTimelineSlipTool, L"Slip", 692, 58},
                {CommandTimelineSlideTool, L"Slide", 754, 58}
            };
            for (const auto& button : buttons)
                CreateWindowExW(0, L"BUTTON", button.text, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                    button.x, 530, button.width, 28, window,
                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(button.id)), instance, nullptr);
            g_timelineList = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
                WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOINTEGRALHEIGHT | LBS_NOTIFY,
                12, 392, 860, 110, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(7100)), instance, nullptr);
            if (!g_timelineStatus || !g_timelineCanvas || !g_timelineList) return -1;
            GPlatform::Editor::ThemeManager::Instance().ApplyToWindow(window);
            return 0;
        }
        case WM_SIZE:
        {
            const int width = LOWORD(lParam), height = HIWORD(lParam);
            if (g_timelineStatus) MoveWindow(g_timelineStatus, 12, 10, (std::max)(100, width - 24), 22, TRUE);
            const int canvasHeight = (std::max)(140, height - 260);
            const int listTop = 50 + canvasHeight;
            const int listHeight = (std::max)(60, height - listTop - 52);
            if (g_timelineCanvas) MoveWindow(g_timelineCanvas, 12, 42, (std::max)(100, width - 24), canvasHeight, TRUE);
            if (g_timelineList) MoveWindow(g_timelineList, 12, listTop, (std::max)(100, width - 24), listHeight, TRUE);
            const int buttonY = (std::max)(130, height - 38);
            for (const int id : {CommandTimelinePlay, CommandTimelinePause, CommandTimelineStop,
                CommandAddVideoTrack, CommandAddAudioTrack, CommandAddTimelineClip, CommandTimelineBlade, CommandSaveTimeline,
                CommandTimelineRollTool, CommandTimelineSlipTool, CommandTimelineSlideTool})
            {
                const HWND button = GetDlgItem(window, id);
                if (button)
                {
                    RECT rect{};
                    GetWindowRect(button, &rect);
                    POINT point{rect.left, rect.top};
                    ScreenToClient(window, &point);
                    MoveWindow(button, point.x, buttonY, rect.right - rect.left, 28, TRUE);
                }
            }
            return 0;
        }
        case WM_CTLCOLORMSGBOX:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSCROLLBAR:
        case WM_CTLCOLORSTATIC:
            return reinterpret_cast<LRESULT>(GPlatform::Editor::ThemeManager::Instance().HandleColorMessage(message, wParam, lParam));
        case WM_DRAWITEM:
            if (GPlatform::Editor::ThemeManager::Instance().DrawButton(
                reinterpret_cast<const DRAWITEMSTRUCT*>(lParam))) return TRUE;
            break;
        case WM_NOTIFY:
            if (const auto* notification = reinterpret_cast<const NMHDR*>(lParam);
                notification && notification->code == NM_CUSTOMDRAW)
                return GPlatform::Editor::ThemeManager::Instance().HandleCustomDraw(notification);
            break;
        case WM_COMMAND:
            if (HIWORD(wParam) == BN_CLICKED && g_mainWindow)
            {
                SendMessageW(g_mainWindow, WM_COMMAND, LOWORD(wParam), 0);
                return 0;
            }
            if (HIWORD(wParam) == LBN_SELCHANGE && g_timelineCanvas && g_timelineList)
            {
                const LRESULT row = SendMessageW(g_timelineList, LB_GETCURSEL, 0, 0);
                const LRESULT itemData = row == LB_ERR ? LB_ERR :
                    SendMessageW(g_timelineList, LB_GETITEMDATA, static_cast<WPARAM>(row), 0);
                if (itemData >= 0 && static_cast<std::size_t>(itemData) < g_timelineListClipIds.size())
                {
                    g_timelineCanvasSelectedClip = g_timelineListClipIds[static_cast<std::size_t>(itemData)];
                    g_timelineCanvasSelectedClips.assign(1, g_timelineCanvasSelectedClip);
                }
                else
                {
                    g_timelineCanvasSelectedClip.clear();
                    g_timelineCanvasSelectedClips.clear();
                }
                InvalidateRect(g_timelineCanvas, nullptr, FALSE);
                return 0;
            }
            break;
        case WM_CLOSE:
            ShowWindow(window, SW_HIDE);
            return 0;
        case WM_DESTROY:
        {
            GPlatform::Editor::GetThemeChangeDispatcher().Unsubscribe(window);
            GPlatform::Editor::ThemeManager::Instance().ClearRootIdentity(window);
            g_timelineWindow = nullptr;
            g_timelineCanvas = nullptr;
            g_timelineList = nullptr;
            g_timelineStatus = nullptr;
            g_timelinePanelRevision = (std::numeric_limits<std::uint64_t>::max)();
            g_timelineCanvasPlayhead = (std::numeric_limits<GPlatform::Timeline::Tick>::min)();
            g_timelineListClipIds.clear();
            g_timelineCanvasSelectedClip.clear();
            g_timelineCanvasSelectedClips.clear();
            g_timelineBladeMode = false;
            g_timelineCanvasDrag = {};
            return 0;
        }
        default:
            return DefWindowProcW(window, message, wParam, lParam);
        }
    }

    void ShowTimelinePanel(HWND owner)
    {
        const auto instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(owner, GWLP_HINSTANCE));
        static bool registered = false;
        if (!registered)
        {
            WNDCLASSEXW canvasClass{};
            canvasClass.cbSize = sizeof(canvasClass);
            canvasClass.lpfnWndProc = TimelineCanvasWindowProcedure;
            canvasClass.hInstance = instance;
            canvasClass.hCursor = LoadCursorW(nullptr, IDC_CROSS);
            canvasClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
            canvasClass.lpszClassName = TimelineCanvasWindowClassName;
            if (RegisterClassExW(&canvasClass) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            {
                MessageBoxW(owner, L"Timeline canvas could not be registered.", WindowTitle, MB_OK | MB_ICONERROR);
                return;
            }

            WNDCLASSEXW panelClass{};
            panelClass.cbSize = sizeof(panelClass);
            panelClass.lpfnWndProc = TimelineWindowProcedure;
            panelClass.hInstance = instance;
            panelClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            panelClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
            panelClass.lpszClassName = TimelineWindowClassName;
            if (RegisterClassExW(&panelClass) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            {
                MessageBoxW(owner, L"Timeline panel window could not be registered.", WindowTitle, MB_OK | MB_ICONERROR);
                return;
            }
            registered = true;
        }
        if (!g_timelineWindow)
            g_timelineWindow = CreateWindowExW(WS_EX_TOOLWINDOW, TimelineWindowClassName,
                L"GPlatform Timeline", WS_OVERLAPPEDWINDOW,
                CW_USEDEFAULT, CW_USEDEFAULT, 900, 640, owner, nullptr, instance, nullptr);
        if (g_timelineWindow)
        {
            GPlatform::Editor::ThemeManager::Instance().SetRootIdentity(g_timelineWindow, "gplatform.timeline");
            GPlatform::Editor::GetThemeChangeDispatcher().Subscribe(g_timelineWindow,
                [](HWND root, const GPlatform::Editor::ThemeChangeSet&) {
                    GPlatform::Editor::ThemeManager::Instance().ApplyToWindow(root);
                    RECT client{};
                    if (GetClientRect(root, &client))
                        SendMessageW(root, WM_SIZE, SIZE_RESTORED,
                            MAKELPARAM(client.right - client.left, client.bottom - client.top));
                    InvalidateRect(root, nullptr, FALSE);
                    if (g_timelineCanvas) InvalidateRect(g_timelineCanvas, nullptr, FALSE);
                    if (g_timelineList) InvalidateRect(g_timelineList, nullptr, FALSE);
                });
            (void)GPlatform::Editor::ThemeManager::Instance().RegisterWidgetTreeLogicalIdentities(g_timelineWindow);
            GPlatform::Editor::ThemeManager::Instance().ApplyToWindow(g_timelineWindow);
            ShowWindow(g_timelineWindow, SW_SHOW);
            SetForegroundWindow(g_timelineWindow);
        }
    }

    void RefreshTimelinePanel()
    {
        if (!g_timelineWindow || !g_timelineCanvas || !g_timelineList || !g_timelineStatus || !g_timeline) return;
        const auto state = g_timeline->Snapshot();
        const auto revision = g_timeline->Revision();
        if (revision != g_timelinePanelRevision)
        {
            SendMessageW(g_timelineList, LB_RESETCONTENT, 0, 0);
            g_timelineListClipIds.clear();
            for (const auto& track : state.tracks)
            {
                const auto trackLabel = (track.type == GPlatform::Timeline::TrackType::Audio ? L"[A] " : L"[V] ") +
                    Utf8ToWide(track.name);
                const auto trackRow = SendMessageW(g_timelineList, LB_ADDSTRING, 0,
                    reinterpret_cast<LPARAM>(trackLabel.c_str()));
                if (trackRow != LB_ERR && trackRow != LB_ERRSPACE)
                    (void)SendMessageW(g_timelineList, LB_SETITEMDATA,
                        static_cast<WPARAM>(trackRow), static_cast<LPARAM>(-1));
                for (const auto& clip : state.clips)
                {
                    if (clip.trackId != track.id) continue;
                    const double seconds = static_cast<double>(clip.timelineStart) /
                        static_cast<double>(GPlatform::Timeline::TicksPerSecond);
                    const auto clipLabel = L"    " + Utf8ToWide(clip.assetId) +
                        L"  @ " + std::to_wstring(seconds) + L"s";
                    const auto clipRow = SendMessageW(g_timelineList, LB_ADDSTRING, 0,
                        reinterpret_cast<LPARAM>(clipLabel.c_str()));
                    if (clipRow != LB_ERR && clipRow != LB_ERRSPACE)
                    {
                        const auto clipIndex = static_cast<LPARAM>(g_timelineListClipIds.size());
                        g_timelineListClipIds.push_back(clip.id);
                        (void)SendMessageW(g_timelineList, LB_SETITEMDATA,
                            static_cast<WPARAM>(clipRow), clipIndex);
                        if (clip.id == g_timelineCanvasSelectedClip)
                            (void)SendMessageW(g_timelineList, LB_SETCURSEL,
                                static_cast<WPARAM>(clipRow), 0);
                    }
                }
            }
            g_timelinePanelRevision = revision;
            InvalidateRect(g_timelineCanvas, nullptr, FALSE);
        }
        if (g_timelinePlayback)
        {
            const auto snapshot = g_timelinePlayback->Snapshot();
            if (snapshot.position != g_timelineCanvasPlayhead)
            {
                g_timelineCanvasPlayhead = snapshot.position;
                InvalidateRect(g_timelineCanvas, nullptr, FALSE);
            }
            const double seconds = static_cast<double>(snapshot.position) /
                static_cast<double>(GPlatform::Timeline::TicksPerSecond);
            const wchar_t* stateText = snapshot.state == GPlatform::Timeline::PlaybackState::Playing ? L"Playing" :
                snapshot.state == GPlatform::Timeline::PlaybackState::Paused ? L"Paused" :
                snapshot.state == GPlatform::Timeline::PlaybackState::Ended ? L"Ended" : L"Stopped";
            const auto text = Utf8ToWide(state.name) + L" | " + std::wstring(stateText) +
                L" | Frame " + std::to_wstring(snapshot.frame) + L" | " +
                std::to_wstring(seconds) + L"s | " + std::to_wstring(state.tracks.size()) +
                L" tracks / " + std::to_wstring(state.clips.size()) + L" clips";
            SetWindowTextW(g_timelineStatus, text.c_str());
        }
        else
        {
            if (state.playhead != g_timelineCanvasPlayhead)
            {
                g_timelineCanvasPlayhead = state.playhead;
                InvalidateRect(g_timelineCanvas, nullptr, FALSE);
            }
            const auto text = Utf8ToWide(state.name) +
                L" | Timeline ready | Playback unavailable (initialize a stereo audio device)";
            SetWindowTextW(g_timelineStatus, text.c_str());
        }
    }

    bool InitializeTimelinePlayback(HWND window)
    {
        if (!g_timeline) return false;
        if (g_timelinePlayback) return true;
        if (!g_gameRuntime.Audio().IsInitialized() && !g_gameRuntime.InitializeAudio())
        {
            const auto audioError = g_gameRuntime.Audio().GetLastError();
            const std::wstring audioErrorWide(audioError.begin(), audioError.end());
            MessageBoxW(window, (L"Timeline audio could not initialize: " + audioErrorWide).c_str(),
                WindowTitle, MB_OK | MB_ICONERROR);
            return false;
        }

        const auto sampleRate = g_gameRuntime.Audio().GetSampleRate();
        const auto channels = g_gameRuntime.Audio().GetChannels();
        if (sampleRate == 0 || channels != GPlatform::Audio::TimelineAudioMixer::OutputChannels)
        {
            MessageBoxW(window, L"Timeline playback requires an initialized stereo audio engine. Reconfigure the audio engine to two channels and retry.", WindowTitle, MB_OK | MB_ICONERROR);
            return false;
        }
        auto mixer = std::make_unique<GPlatform::Audio::TimelineAudioMixer>();
        GPlatform::Timeline::TimelinePlaybackRuntimeConfig config;
        config.audioSampleRate = sampleRate;
        config.audioChannels = channels;
        auto playback = std::make_unique<GPlatform::Timeline::TimelinePlaybackRuntime>(
            *g_timeline, g_assets, g_project.GetRootDirectory(), g_gameRuntime.Audio(),
            *mixer, g_panels.GetVideoPreviewViewport(), config);
        if (!playback->Initialize())
        {
            playback->Shutdown();
            MessageBoxW(window, L"Timeline playback could not attach to the audio engine.", WindowTitle, MB_OK | MB_ICONERROR);
            return false;
        }
        g_timelineMixer = std::move(mixer);
        g_timelinePlayback = std::move(playback);
        return true;
    }

    bool PersistTimelineFileAndProjectReference() noexcept
    {
        if (!g_timeline) return true;
        if (g_timelinePath.empty() || !g_project.IsOpen() ||
            !GPlatform::Timeline::TimelineSerializer::Save(*g_timeline, g_timelinePath))
            return false;
        std::error_code error;
        const auto relative = std::filesystem::relative(g_timelinePath, g_project.GetRootDirectory(), error);
        return !error && g_project.SetStartTimeline(relative);
    }

    void DestroyTimelineSession() noexcept
    {
        if (g_timelinePlayback)
        {
            g_timelinePlayback->Stop();
            (void)g_timelinePlayback->Update();
            g_timelinePlayback->DetachViewport();
            g_timelinePlayback->Shutdown();
            g_timelinePlayback.reset();
        }
        g_timelineMixer.reset();
        g_timeline.reset();
        g_timelinePath.clear();
        g_projectAutoSave.Reset();
        g_timelineCanvasSelectedClip.clear();
        g_timelineCanvasSelectedClips.clear();
        g_timelineBladeMode = false;
        g_timelineCanvasDrag = {};
        g_timelinePanelRevision = (std::numeric_limits<std::uint64_t>::max)();
        g_timelineCanvasPlayhead = (std::numeric_limits<GPlatform::Timeline::Tick>::min)();
    }

    bool CreateTimelineSession(HWND window, bool loadExisting, const std::filesystem::path& requestedPath = {})
    {
        if (!g_project.IsOpen())
        {
            MessageBoxW(window, L"Create or open a project before using Timeline.", WindowTitle, MB_OK | MB_ICONINFORMATION);
            return false;
        }
        auto timeline = std::make_unique<GPlatform::Timeline::TimelineEngine>();
        const auto* projectManifest = g_project.GetManifest();
        if (!projectManifest) return false;
        const auto defaultPath = g_project.GetRootDirectory() / projectManifest->startTimeline;
        auto selectedPath = requestedPath.empty() ? defaultPath : requestedPath;
        if (!loadExisting && requestedPath.empty() && std::filesystem::exists(selectedPath))
        {
            const auto baseName = defaultPath.stem().wstring().empty()
                ? std::wstring(L"Main") : defaultPath.stem().wstring();
            const auto extension = defaultPath.extension().wstring().empty()
                ? std::wstring(L".gtimeline") : defaultPath.extension().wstring();
            for (std::uint32_t suffix = 2; suffix != 0; ++suffix)
            {
                auto candidate = defaultPath.parent_path() /
                    (baseName + L" " + std::to_wstring(suffix) + extension);
                if (!std::filesystem::exists(candidate))
                {
                    selectedPath = std::move(candidate);
                    break;
                }
            }
        }
        std::error_code timelinePathError;
        const auto canonicalProjectRoot = std::filesystem::weakly_canonical(
            g_project.GetRootDirectory(), timelinePathError);
        if (timelinePathError) return false;
        const auto canonicalTimelinePath = std::filesystem::weakly_canonical(
            selectedPath, timelinePathError);
        if (timelinePathError) return false;
        const auto timelineRelativePath = canonicalTimelinePath.lexically_relative(canonicalProjectRoot);
        if (timelineRelativePath.empty() || timelineRelativePath.is_absolute() ||
            *timelineRelativePath.begin() == L"..")
        {
            MessageBoxW(window, L"The active Timeline path resolves outside the project directory.", WindowTitle, MB_OK | MB_ICONERROR);
            return false;
        }
        selectedPath = canonicalTimelinePath;
        const bool fileExists = std::filesystem::is_regular_file(selectedPath);
        bool loaded = false;
        if (loadExisting && fileExists)
        {
            loaded = GPlatform::Timeline::TimelineSerializer::Load(*timeline, selectedPath);
            if (!loaded)
            {
                MessageBoxW(window, L"The selected Timeline file is invalid or unsupported. The existing file was not overwritten.", WindowTitle, MB_OK | MB_ICONERROR);
                return false;
            }
        }
        else if (loadExisting && !requestedPath.empty())
        {
            MessageBoxW(window, L"The selected Timeline file does not exist.", WindowTitle, MB_OK | MB_ICONERROR);
            return false;
        }
        if (!loaded)
        {
            const auto timelineName = WideToUtf8(selectedPath.stem().wstring());
            if (timelineName.empty() || !timeline->SetName(timelineName))
                (void)timeline->SetName("Main");
            (void)timeline->SetDuration(60 * GPlatform::Timeline::TicksPerSecond);
            if (!timeline->AddTrack(GPlatform::Timeline::TrackType::Video, "Video 1") ||
                !timeline->AddTrack(GPlatform::Timeline::TrackType::Audio, "Audio 1"))
            {
                MessageBoxW(window, L"Default Timeline tracks could not be created.", WindowTitle, MB_OK | MB_ICONERROR);
                return false;
            }
        }

        if (g_timeline && !g_timelinePath.empty())
            (void)PersistTimelineFileAndProjectReference();
        DestroyTimelineSession();
        g_timeline = std::move(timeline);
        g_timelinePath = selectedPath;
        if (loaded && GPlatform::Project::ProjectRecoveryService::HasRecovery(g_project.GetRootDirectory()))
        {
            const int recover = MessageBoxW(window,
                L"Unsaved project recovery data is available for the Scene, Timeline and asset index. Restore it?",
                L"Project Recovery", MB_YESNO | MB_ICONQUESTION);
            if (recover == IDNO)
                GPlatform::Project::ProjectRecoveryService::Discard(g_project.GetRootDirectory());
            if (recover == IDYES)
            {
                const auto* recoveryManifest = g_project.GetManifest();
                const bool recovered = recoveryManifest &&
                    GPlatform::Project::ProjectRecoveryService::RestoreProjectState(
                        g_project.GetRootDirectory(), *g_timeline, g_scenes, g_assets,
                        recoveryManifest->assetDirectory);
                if (recovered)
                {
                    const auto* activeScene = g_scenes.GetCurrentScene();
                    const bool sceneSaved = !activeScene || !activeScene->dirty ||
                        g_scenes.SaveCurrentScene();
                    const bool documentSaved = sceneSaved &&
                        GPlatform::Project::ProjectDocument::Save(
                            g_project, *g_timeline, g_assets, g_timelinePath);
                    if (documentSaved)
                    {
                        GPlatform::Project::ProjectRecoveryService::Discard(g_project.GetRootDirectory());
                        g_projectAutoSave.MarkSaved(*g_timeline);
                    }
                }
            }
        }
        if (!loaded && !GPlatform::Timeline::TimelineSerializer::Save(*g_timeline, g_timelinePath))
            MessageBoxW(window, L"Timeline was created in memory, but its project file could not be saved.", WindowTitle, MB_OK | MB_ICONWARNING);
        if (!PersistTimelineFileAndProjectReference() || !g_project.Save())
            MessageBoxW(window, L"Timeline is open, but its active project reference could not be saved.", WindowTitle, MB_OK | MB_ICONWARNING);
        else
            g_projectAutoSave.MarkSaved(*g_timeline);
        // Editing and persistence remain available if no audio device is present.
        (void)InitializeTimelinePlayback(window);
        return true;
    }

    void OpenTimeline(HWND window)
    {
        if (!g_project.IsOpen())
        {
            MessageBoxW(window, L"Open a project before opening a Timeline.", WindowTitle, MB_OK | MB_ICONINFORMATION);
            return;
        }
        constexpr wchar_t filter[] = L"GPlatform Timeline (*.gtimeline)\0*.gtimeline\0All Files (*.*)\0*.*\0\0";
        const auto path = ChooseFile(window, false, filter, L"gtimeline");
        if (path.empty()) return;
        std::error_code error;
        const auto root = std::filesystem::weakly_canonical(g_project.GetRootDirectory(), error);
        if (error) return;
        const auto candidate = std::filesystem::weakly_canonical(path, error);
        if (error) return;
        const auto relative = candidate.lexically_relative(root);
        if (relative.empty() || relative.is_absolute() ||
            (relative.begin() != relative.end() && *relative.begin() == L".."))
        {
            MessageBoxW(window, L"Timeline files must be stored inside the active project folder so their asset references remain portable.", WindowTitle, MB_OK | MB_ICONWARNING);
            return;
        }
        if (g_timeline && !g_timelinePath.empty())
            (void)GPlatform::Timeline::TimelineSerializer::Save(*g_timeline, g_timelinePath);
        (void)CreateTimelineSession(window, true, candidate);
    }

    bool SaveTimeline(HWND window)
    {
        if (!g_timeline || g_timelinePath.empty())
        {
            MessageBoxW(window, L"Create or open a Timeline first.", WindowTitle, MB_OK | MB_ICONINFORMATION);
            return false;
        }
        if (!PersistTimelineFileAndProjectReference() || !g_project.Save())
        {
            MessageBoxW(window, L"Timeline or its active project reference could not be saved.", WindowTitle, MB_OK | MB_ICONERROR);
            return false;
        }
        GPlatform::Project::ProjectRecoveryService::DiscardTimeline(g_project.GetRootDirectory());
        g_projectAutoSave.MarkSaved(*g_timeline);
        return true;
    }

    // Timeline edits are model transactions, but persistence is a separate
    // operation. If saving an edit fails, undo that transaction and persist
    // the restored model so the editor does not silently retain an unsaved edit.
    bool SaveTimelineEditOrRollback(HWND window)
    {
        if (SaveTimeline(window)) return true;
        if (!g_timeline || !g_timeline->Undo())
        {
            MessageBoxW(window, L"The Timeline edit could not be saved and its in-memory rollback also failed. Do not continue editing until the project is recovered.", WindowTitle, MB_OK | MB_ICONERROR);
            return false;
        }
        if (!PersistTimelineFileAndProjectReference() || !g_project.Save())
        {
            MessageBoxW(window, L"The edit was undone in memory, but the restored Timeline could not be persisted. The project remains in a recovery-required state.", WindowTitle, MB_OK | MB_ICONERROR);
            return false;
        }
        GPlatform::Project::ProjectRecoveryService::DiscardTimeline(g_project.GetRootDirectory());
        g_projectAutoSave.MarkSaved(*g_timeline);
        RefreshTimelinePanel();
        return false;
    }

    void AddTimelineTrack(HWND window, GPlatform::Timeline::TrackType type)
    {
        if (!g_timeline) { MessageBoxW(window, L"Create or open a Timeline first.", WindowTitle, MB_OK | MB_ICONINFORMATION); return; }
        const auto state = g_timeline->Snapshot();
        const auto count = std::count_if(state.tracks.begin(), state.tracks.end(),
            [type](const auto& track) { return track.type == type; });
        const std::string prefix = type == GPlatform::Timeline::TrackType::Video ? "Video " : "Audio ";
        if (!g_timeline->AddTrack(type, prefix + std::to_string(count + 1)))
            MessageBoxW(window, L"Track could not be added.", WindowTitle, MB_OK | MB_ICONERROR);
        else (void)SaveTimeline(window);
    }


    bool CommitTimelineAssetDrop(HWND owner, POINT screenPoint)
    {
        if (!g_timelineAssetDragActive || g_timelineAssetDragId.empty() ||
            !g_timeline || !g_project.IsOpen() || !g_timelineCanvas) return false;

        RECT canvasRect{};
        if (!GetWindowRect(g_timelineCanvas, &canvasRect) || !PtInRect(&canvasRect, screenPoint))
            return false;
        POINT canvasPoint = screenPoint;
        if (!ScreenToClient(g_timelineCanvas, &canvasPoint)) return false;
        RECT canvasClient{};
        if (!GetClientRect(g_timelineCanvas, &canvasClient) ||
            canvasPoint.x < TimelineLabelWidth() || canvasPoint.y < TimelineRulerHeight() ||
            canvasPoint.x >= canvasClient.right || canvasPoint.y >= canvasClient.bottom)
            return false;

        const auto* asset = g_assets.FindById(g_timelineAssetDragId);
        if (!asset || (asset->type != GPlatform::Project::AssetType::Audio &&
            asset->type != GPlatform::Project::AssetType::Video) ||
            asset->metadata.duration100ns == 0 ||
            asset->metadata.duration100ns > static_cast<std::uint64_t>(
                (std::numeric_limits<GPlatform::Timeline::Tick>::max)()))
            return false;

        std::error_code fileError;
        const auto assetPath = g_project.GetRootDirectory() / asset->relativePath;
        if (!std::filesystem::is_regular_file(assetPath, fileError) || fileError) return false;

        const auto state = g_timeline->Snapshot();
        const auto trackId = TimelineCanvasTrackAtY(state, canvasPoint.y);
        if (!trackId) return false;
        const auto target = std::find_if(state.tracks.begin(), state.tracks.end(),
            [&](const auto& track) { return track.id == *trackId; });
        const auto requiredType = asset->type == GPlatform::Project::AssetType::Video
            ? GPlatform::Timeline::TrackType::Video : GPlatform::Timeline::TrackType::Audio;
        if (target == state.tracks.end() || target->type != requiredType ||
            !target->enabled || target->locked) return false;

        const auto start = TimelineTickAtCanvasX(g_timelineCanvas, canvasPoint.x);
        const auto duration = static_cast<GPlatform::Timeline::Tick>(asset->metadata.duration100ns);
        if (start < 0 || duration <= 0 ||
            duration > (std::numeric_limits<GPlatform::Timeline::Tick>::max)() - start)
            return false;
        const auto end = start + duration;
        if (end > state.duration && !g_timeline->SetDuration(end)) return false;

        const auto clipId = g_timeline->AddClip(target->id, asset->id, 0, duration, start);
        if (!clipId)
        {
            if (end > state.duration) (void)g_timeline->Undo();
            return false;
        }
        if (!SaveTimeline(owner))
        {
            // AddClip and the optional duration extension are separate engine
            // transactions. Roll both back in reverse order so a failed disk
            // save never leaves an unsaved clip in the live editor model.
            const bool clipRolledBack = g_timeline->Undo();
            const bool durationRolledBack = end <= state.duration ||
                (clipRolledBack && g_timeline->Undo());
            if (clipRolledBack && durationRolledBack)
            {
                if (g_timelinePlayback)
                {
                    (void)g_timelinePlayback->Seek(state.playhead);
                    (void)g_timelinePlayback->Update();
                }
                else
                {
                    (void)g_timeline->SetPlaybackPosition(state.playhead);
                }
                // SaveTimeline may have written the timeline file before the
                // project-reference save failed. Best-effort restoration keeps
                // the serialized timeline aligned with the rolled-back model.
                (void)PersistTimelineFileAndProjectReference();
                (void)g_project.Save();
            }
            g_timelineCanvasSelectedClip.clear();
            g_timelineCanvasSelectedClips.clear();
            g_timelinePanelRevision = (std::numeric_limits<std::uint64_t>::max)();
            RefreshTimelinePanel();
            if (g_timelineCanvas) InvalidateRect(g_timelineCanvas, nullptr, FALSE);
            return false;
        }

        g_timelineCanvasSelectedClip = *clipId;
        g_timelineCanvasSelectedClips = {*clipId};
        g_timelineCanvasSelectedMarker.clear();
        if (g_timelinePlayback)
        {
            (void)g_timelinePlayback->Seek(start);
            (void)g_timelinePlayback->Update();
        }
        else
        {
            (void)g_timeline->SetPlaybackPosition(start);
        }
        g_timelinePanelRevision = (std::numeric_limits<std::uint64_t>::max)();
        RefreshTimelinePanel();
        if (g_timelineCanvas) InvalidateRect(g_timelineCanvas, nullptr, FALSE);
        return true;
    }

    void AddTimelineClip(HWND window, bool insertAtPlayhead = false, bool overwriteAtPlayhead = false)
    {
        if (!g_timeline || !g_project.IsOpen())
        {
            MessageBoxW(window, L"Create or open a project Timeline first.", WindowTitle, MB_OK | MB_ICONINFORMATION);
            return;
        }
        constexpr wchar_t filter[] = L"Media Files (*.mp4;*.mov;*.mkv;*.wav;*.mp3;*.flac)\0*.mp4;*.mov;*.mkv;*.wav;*.mp3;*.flac\0All Files (*.*)\0*.*\0\0";
        const auto selected = ChooseFile(window, false, filter, nullptr);
        if (selected.empty()) return;
        std::error_code error;
        const auto relative = std::filesystem::relative(selected, g_project.GetRootDirectory(), error);
        if (error || relative.empty())
        {
            MessageBoxW(window, L"Choose a media file already imported into this project's Assets folder.", WindowTitle, MB_OK | MB_ICONINFORMATION);
            return;
        }
        const auto* asset = g_assets.FindByPath(relative);
        if (!asset || (asset->type != GPlatform::Project::AssetType::Audio &&
            asset->type != GPlatform::Project::AssetType::Video) || asset->metadata.duration100ns == 0 ||
            asset->metadata.duration100ns > static_cast<std::uint64_t>((std::numeric_limits<GPlatform::Timeline::Tick>::max)()))
        {
            MessageBoxW(window, L"The selected file is not a registered audio/video asset with verified duration metadata. Import or rescan it first.", WindowTitle, MB_OK | MB_ICONWARNING);
            return;
        }
        const auto type = asset->type == GPlatform::Project::AssetType::Video
            ? GPlatform::Timeline::TrackType::Video : GPlatform::Timeline::TrackType::Audio;
        const auto state = g_timeline->Snapshot();
        const GPlatform::Timeline::Track* target = nullptr;
        for (const auto& track : state.tracks)
            if (track.type == type && track.enabled && !track.locked)
            { target = &track; break; }
        if (!target)
        {
            MessageBoxW(window, L"Add an unlocked matching audio or video track first.", WindowTitle, MB_OK | MB_ICONINFORMATION);
            return;
        }
        GPlatform::Timeline::Tick start = insertAtPlayhead || overwriteAtPlayhead ? state.playhead : 0;
        if (!insertAtPlayhead && !overwriteAtPlayhead)
            for (const auto& clip : state.clips)
                if (clip.trackId == target->id)
                    if (const auto end = clip.TimelineEnd()) start = (std::max)(start, *end);
        const auto duration = static_cast<GPlatform::Timeline::Tick>(asset->metadata.duration100ns);
        const auto end = start + duration;
        bool inserted = false;
        if (end > start)
        {
            if (insertAtPlayhead)
                inserted = g_timeline->InsertClipAt(target->id, asset->id, 0, duration, start).has_value();
            else if (overwriteAtPlayhead)
                inserted = g_timeline->OverwriteClipAt(target->id, asset->id, 0, duration, start).has_value();
            else
                inserted = g_timeline->SetDuration((std::max)(state.duration, end)) &&
                    g_timeline->AddClip(target->id, asset->id, 0, duration, start).has_value();
        }
        if (!inserted)
        {
            MessageBoxW(window, L"Media clip could not be inserted into the Timeline. Check the target track, playhead position and timeline duration.", WindowTitle, MB_OK | MB_ICONERROR);
            return;
        }
        (void)SaveTimeline(window);
        g_timelinePanelRevision = (std::numeric_limits<std::uint64_t>::max)();
        if (g_timelineCanvas) InvalidateRect(g_timelineCanvas, nullptr, FALSE);
    }

    std::optional<std::string> SelectedTimelineClipId()
    {
        if (!g_timeline) return std::nullopt;
        if (!g_timelineCanvasSelectedClip.empty())
        {
            const auto state = g_timeline->Snapshot();
            const auto found = std::find_if(state.clips.begin(), state.clips.end(),
                [](const auto& clip) { return clip.id == g_timelineCanvasSelectedClip; });
            if (found != state.clips.end()) return g_timelineCanvasSelectedClip;
            g_timelineCanvasSelectedClip.clear();
        }
        if (!g_timelineList) return std::nullopt;
        const LRESULT row = SendMessageW(g_timelineList, LB_GETCURSEL, 0, 0);
        if (row == LB_ERR) return std::nullopt;
        const LRESULT itemData = SendMessageW(g_timelineList, LB_GETITEMDATA, static_cast<WPARAM>(row), 0);
        if (itemData == LB_ERR || itemData < 0 ||
            static_cast<std::size_t>(itemData) >= g_timelineListClipIds.size())
            return std::nullopt;
        g_timelineCanvasSelectedClip = g_timelineListClipIds[static_cast<std::size_t>(itemData)];
        return g_timelineCanvasSelectedClip;
    }

    void SplitSelectedTimelineClip(HWND window)
    {
        const auto selected = SelectedTimelineClipId();
        if (!g_timeline || !selected)
        {
            MessageBoxW(window, L"Select a clip row in the Timeline panel first.", WindowTitle, MB_OK | MB_ICONINFORMATION);
            return;
        }
        const auto state = g_timeline->Snapshot();
        const auto rightClip = g_timeline->SplitClip(*selected, state.playhead);
        if (!rightClip)
        {
            MessageBoxW(window, L"The playhead must be strictly inside the selected clip to split it.", WindowTitle, MB_OK | MB_ICONWARNING);
            return;
        }
        if (SaveTimelineEditOrRollback(window))
        {
            g_timelineCanvasSelectedClip = *rightClip;
            g_timelineCanvasSelectedClips = {*rightClip};
            SelectTimelineClipListItem(*rightClip);
        }
        RefreshTimelinePanel();
        if (g_timelineCanvas) InvalidateRect(g_timelineCanvas, nullptr, FALSE);
    }

    void RippleTrimSelectedTimelineClip(HWND window, bool trimStart)
    {
        const auto selected = SelectedTimelineClipId();
        if (!g_timeline || !selected)
        {
            MessageBoxW(window, L"Select a clip row in the Timeline panel first.", WindowTitle, MB_OK | MB_ICONINFORMATION);
            return;
        }
        const auto state = g_timeline->Snapshot();
        const auto found = std::find_if(state.clips.begin(), state.clips.end(),
            [&](const auto& clip) { return clip.id == *selected; });
        if (found == state.clips.end() || state.playhead <= found->timelineStart)
        {
            MessageBoxW(window, L"The playhead must be inside the selected clip.", WindowTitle, MB_OK | MB_ICONWARNING);
            return;
        }
        const auto end = found->TimelineEnd();
        if (!end || state.playhead >= *end)
        {
            MessageBoxW(window, L"The playhead must be before the selected clip's end.", WindowTitle, MB_OK | MB_ICONWARNING);
            return;
        }
        const long double sourceOffset = static_cast<long double>(state.playhead - found->timelineStart) *
            static_cast<long double>(found->playbackRate);
        const auto maxTick = (std::numeric_limits<GPlatform::Timeline::Tick>::max)();
        if (!std::isfinite(sourceOffset) || sourceOffset <= 0.0L ||
            sourceOffset > static_cast<long double>(maxTick - found->sourceIn))
            return;
        const auto sourceCut = found->sourceIn + static_cast<GPlatform::Timeline::Tick>(std::llround(sourceOffset));
        const bool changed = trimStart
            ? g_timeline->RippleTrimClip(found->id, sourceCut, found->sourceOut, true)
            : g_timeline->RippleTrimClip(found->id, found->sourceIn, sourceCut, true);
        if (!changed)
        {
            MessageBoxW(window, L"Ripple trim was rejected because it would create an invalid clip or timeline state.", WindowTitle, MB_OK | MB_ICONWARNING);
            return;
        }
        (void)SaveTimeline(window);
        RefreshTimelinePanel();
    }

    void DeleteSelectedTimelineClip(HWND window)
    {
        const auto selected = SelectedTimelineClipId();
        if (!g_timeline || !selected)
        {
            MessageBoxW(window, L"Select a clip row in the Timeline panel first.", WindowTitle, MB_OK | MB_ICONINFORMATION);
            return;
        }
        if (!g_timeline->RippleDeleteClip(*selected))
        {
            MessageBoxW(window, L"The selected clip could not be ripple-deleted. Its track may be locked or the timeline state is invalid.", WindowTitle, MB_OK | MB_ICONWARNING);
            return;
        }
        g_timelineCanvasSelectedClip.clear();
        (void)SaveTimeline(window);
        RefreshTimelinePanel();
    }

    void ResetAssetPipeline()
    {
        g_panels.SetPreviewMesh({});
        // GPU resources are released with the viewport when the project changes.
        g_assetPipeline.reset();
    }

    void RefreshAssetPipeline()
    {
        ResetAssetPipeline();
        g_panels.ClearModelAssets();
        const auto* manifest = g_project.GetManifest();
        if (manifest)
        {
            g_panels.SetProjectAssetContext(g_project.GetRootDirectory(), manifest->assetDirectory, &g_assets);
            g_assetPipeline = std::make_unique<GPlatform::Project::AssetPipeline>(
                g_assets, g_runtime.Resources(), g_project.GetRootDirectory());
            for (const auto& asset : g_assets.GetAssets())
            {
                if (asset.type != GPlatform::Project::AssetType::Model) continue;
                auto mesh = g_assetPipeline->LoadModel(asset.id);
                if (mesh) (void)g_panels.SetModelAsset(asset.id, std::move(mesh));
            }
        }
        else g_panels.SetProjectAssetContext({}, {}, nullptr);
        (void)g_panels.SetPreviewMesh({});
        g_panels.SetAssetCatalog(g_assets.GetAssets());
    }

    void ConnectEngineEvents()
    {
        auto& events = g_runtime.Events();
        events.Subscribe<GPlatform::Scene::SceneActivatedEvent>([](const auto&)
        {
            RefreshEditor(g_mainWindow);
            if (g_mainWindow) UpdateWindowTitle(g_mainWindow);
        });
        events.Subscribe<GPlatform::Scene::EntityCreatedEvent>([](const auto& event)
        {
            if (auto* scene = g_scenes.GetCurrentScene()) scene->dirty = true;
            (void)event;
            RefreshEditor(g_mainWindow);
        });
        events.Subscribe<GPlatform::Scene::EntityDestroyedEvent>([](const auto&)
        {
            if (auto* scene = g_scenes.GetCurrentScene()) scene->dirty = true;
            RefreshEditor(g_mainWindow);
        });
        events.Subscribe<GPlatform::Scene::EntityUpdatedEvent>([](const auto&)
        {
            if (auto* scene = g_scenes.GetCurrentScene()) scene->dirty = true;
        });
        events.Subscribe<GPlatform::Scene::ComponentChangedEvent>([](const auto&)
        {
            if (auto* scene = g_scenes.GetCurrentScene()) scene->dirty = true;
        });
    }

    bool RegisterApplicationCompositionStages()
    {
        if (!g_application.AddStage("Level 6 Core Engine Runtime",
            [] {
                if (g_runtime.Initialize(GetEngineConfigPath())) return true;
                g_runtime.Shutdown();
                return false;
            },
            [] { g_runtime.Shutdown(); })) return false;

        if (!g_application.AddStage("Level 6 Game Runtime",
            [] {
                if (g_gameRuntime.Initialize()) return true;
                g_gameRuntime.Shutdown();
                return false;
            },
            [] { g_gameRuntime.Shutdown(); })) return false;

        if (!g_application.AddStage("Level 3 Scene Services",
            [] {
                try
                {
                    g_scenes.SetEventBus(&g_runtime.Events());
                    g_asyncSceneLoader =
                        std::make_unique<GPlatform::Scene::AsyncSceneLoader>(g_runtime.Jobs());
                    ConnectEngineEvents();
                    (void)g_scenes.NewScene();
                    return true;
                }
                catch (...)
                {
                    CancelPendingSceneLoad();
                    g_asyncSceneLoader.reset();
                    g_scenes.Close();
                    return false;
                }
            },
            [] {
                CancelPendingSceneLoad();
                g_asyncSceneLoader.reset();
                g_scenes.Close();
            })) return false;

        return g_application.AddStage("Level 10 Editor Document Services",
            [] { return true; },
            [] {
                DestroyTimelineSession();
                ResetAssetPipeline();
                g_assets.Clear();
                g_project.Close();
            });
    }

    void UpdateWindowTitle(HWND window)
    {
        const auto* manifest = g_project.GetManifest();
        if (!manifest)
        {
            SetWindowTextW(window, WindowTitle);
            return;
        }
        const std::wstring title = manifest->name + L" - GPlatform";
        SetWindowTextW(window, title.c_str());
    }

    void NewProject(HWND window)
    {
        GPlatform::Editor::CloseAudioEditorWindow();
        constexpr wchar_t filter[] = L"GPlatform Project (*.gproj)\0*.gproj\0All Files (*.*)\0*.*\0\0";
        const auto path = ChooseFile(window, true, filter, L"gproj");
        if (path.empty()) return;
        CancelPendingSceneLoad();

        if (g_project.IsOpen())
        {
            const bool sceneSaved = !g_scenes.GetCurrentScene() ||
                !g_scenes.GetCurrentScene()->dirty || g_scenes.SaveCurrentScene();
            const bool projectSaved = g_timeline && !g_timelinePath.empty()
                ? GPlatform::Project::ProjectDocument::Save(
                    g_project, *g_timeline, g_assets, g_timelinePath)
                : g_project.Save();
            if (!sceneSaved || !projectSaved)
            {
                MessageBoxW(window,
                    L"The current project could not be saved completely. Creating a new project was cancelled.",
                    WindowTitle, MB_OK | MB_ICONERROR);
                return;
            }
            GPlatform::Project::ProjectRecoveryService::Discard(g_project.GetRootDirectory());
        }
        if (!g_project.Create(path, path.stem().wstring()))
        {
            MessageBoxW(window, L"Could not create the project. Check the selected folder permissions.", WindowTitle, MB_OK | MB_ICONERROR);
            return;
        }
        DestroyTimelineSession();
        (void)g_gameRuntime.LoadProject(g_project.GetManifestPath());
        ResetAssetPipeline();
        g_runtime.Resources().Clear();
        g_assets.Clear();
        const auto* manifest = g_project.GetManifest();
        (void)g_assets.Scan(g_project.GetRootDirectory(), manifest->assetDirectory);
        RefreshAssetPipeline();
        (void)g_scenes.OpenScene(g_project.GetRootDirectory() / manifest->startScene);
        (void)CreateTimelineSession(window, true);
        RefreshEditor(window);
        UpdateWindowTitle(window);
    }

    void OpenProject(HWND window)
    {
        GPlatform::Editor::CloseAudioEditorWindow();
        constexpr wchar_t filter[] = L"GPlatform Project (*.gproj)\\0*.gproj\\0All Files (*.*)\\0*.*\\0\\0";
        const auto path = ChooseFile(window, false, filter, L"gproj");
        if (path.empty()) return;
        CancelPendingSceneLoad();

        if (g_project.IsOpen())
        {
            const bool sceneSaved = !g_scenes.GetCurrentScene() ||
                !g_scenes.GetCurrentScene()->dirty || g_scenes.SaveCurrentScene();
            const bool projectSaved = g_timeline && !g_timelinePath.empty()
                ? GPlatform::Project::ProjectDocument::Save(
                    g_project, *g_timeline, g_assets, g_timelinePath)
                : g_project.Save();
            if (!sceneSaved || !projectSaved)
            {
                MessageBoxW(window,
                    L"The current project could not be saved completely. The project switch was cancelled.",
                    WindowTitle, MB_OK | MB_ICONERROR);
                return;
            }
            GPlatform::Project::ProjectRecoveryService::Discard(g_project.GetRootDirectory());
        }

        GPlatform::Project::ProjectManager candidateProject;
        GPlatform::Project::AssetRegistry candidateAssets;
        auto candidateTimeline = std::make_unique<GPlatform::Timeline::TimelineEngine>();
        std::filesystem::path candidateTimelinePath;
        if (!GPlatform::Project::ProjectDocument::Load(candidateProject, *candidateTimeline,
            candidateAssets, path, candidateTimelinePath))
        {
            MessageBoxW(window,
                L"The selected project, Timeline or asset index is invalid. The active project was left unchanged.",
                WindowTitle, MB_OK | MB_ICONERROR);
            return;
        }

        // Transfer candidate contents into the live, synchronized registry. Its
        // mutexes and snapshot lifetime rules intentionally prohibit assignment.
        if (!g_assets.ReplaceContentsFrom(std::move(candidateAssets)))
        {
            MessageBoxW(window,
                L"The validated project asset index could not be published. The active project was left unchanged.",
                WindowTitle, MB_OK | MB_ICONERROR);
            return;
        }

        // Retire services that hold references to the old project before publishing
        // the fully validated candidate state.
        DestroyTimelineSession();
        ResetAssetPipeline();
        g_project = std::move(candidateProject);
        g_timeline = std::move(candidateTimeline);
        g_timelinePath = std::move(candidateTimelinePath);
        g_projectAutoSave.MarkSaved(*g_timeline);
        g_runtime.Resources().Clear();
        RefreshAssetPipeline();

        const auto* manifest = g_project.GetManifest();
        if (!manifest || !g_scenes.OpenScene(g_project.GetRootDirectory() / manifest->startScene))
            (void)g_scenes.NewScene(L"Main");

        if (GPlatform::Project::ProjectRecoveryService::HasRecovery(g_project.GetRootDirectory()))
        {
            const int recover = MessageBoxW(window,
                L"Unsaved project recovery data is available for the Scene, Timeline and asset index. Restore it?",
                L"Project Recovery", MB_YESNO | MB_ICONQUESTION);
            if (recover == IDNO)
                GPlatform::Project::ProjectRecoveryService::Discard(g_project.GetRootDirectory());
            if (recover == IDYES)
            {
                const auto* recoveryManifest = g_project.GetManifest();
                const bool recovered = recoveryManifest &&
                    GPlatform::Project::ProjectRecoveryService::RestoreProjectState(
                        g_project.GetRootDirectory(), *g_timeline, g_scenes, g_assets,
                        recoveryManifest->assetDirectory);
                if (recovered)
                {
                    const auto* activeScene = g_scenes.GetCurrentScene();
                    const bool sceneSaved = !activeScene || !activeScene->dirty ||
                        g_scenes.SaveCurrentScene();
                    const bool documentSaved = sceneSaved &&
                        GPlatform::Project::ProjectDocument::Save(
                            g_project, *g_timeline, g_assets, g_timelinePath);
                    if (documentSaved)
                    {
                        GPlatform::Project::ProjectRecoveryService::Discard(g_project.GetRootDirectory());
                        g_projectAutoSave.MarkSaved(*g_timeline);
                    }
                }
            }
        }

        (void)InitializeTimelinePlayback(window);
        RefreshEditor(window);
        UpdateWindowTitle(window);
    }

    bool SaveProject(HWND window)
    {
        if (!g_project.IsOpen() || !g_timeline || g_timelinePath.empty())
        {
            MessageBoxW(window, L"Create or open a project and Timeline first.", WindowTitle, MB_OK | MB_ICONINFORMATION);
            return false;
        }
        const bool sceneSaved = !g_scenes.GetCurrentScene() ||
            !g_scenes.GetCurrentScene()->dirty || g_scenes.SaveCurrentScene();
        const bool saved = sceneSaved && GPlatform::Project::ProjectDocument::Save(
            g_project, *g_timeline, g_assets, g_timelinePath);
        if (saved)
        {
            GPlatform::Project::ProjectRecoveryService::Discard(g_project.GetRootDirectory());
            g_projectAutoSave.MarkSaved(*g_timeline);
            if (!g_gameRuntime.IsPlaying())
                (void)g_gameRuntime.LoadProject(g_project.GetManifestPath());
            g_runtime.Resources().Clear();
            RefreshAssetPipeline();
            return true;
        }
        MessageBoxW(window, L"ProjectDocument could not commit the Scene, Timeline, asset index and project manifest.", WindowTitle, MB_OK | MB_ICONERROR);
        return false;
    }

    void ExportProjectPackage(HWND window)
    {
        if (!g_project.IsOpen())
        {
            MessageBoxW(window, L"Create or open a project before exporting it.", WindowTitle, MB_OK | MB_ICONINFORMATION);
            return;
        }
        // Export only a coherent, committed project state. A failed save must never
        // produce a package that mixes current editor memory with stale disk files.
        if (!SaveProject(window)) return;

        constexpr wchar_t filter[] = L"GPlatform Project Package (*.gpack)\0*.gpack\0All Files (*.*)\0*.*\0\0";
        const auto output = ChooseFile(window, true, filter, L"gpack");
        if (output.empty()) return;

        if (!g_projectExportService.StartExport(g_project.GetManifestPath(), output))
        {
            MessageBoxW(window, L"An export job is already running or could not be started.",
                L"GPlatform Export", MB_OK | MB_ICONWARNING);
            return;
        }
        g_exportNotificationPending = true;
        SetTimer(window, 2, 200, nullptr);
        MessageBoxW(window, L"Project export started in the background. The editor remains responsive; completion and integrity reports will be shown when ready.",
            L"GPlatform Export", MB_OK | MB_ICONINFORMATION);
    }

    bool IsPathWithin(const std::filesystem::path& child, const std::filesystem::path& parent)
    {
        const auto relative = child.lexically_relative(parent);
        if (relative.empty()) return child == parent;
        return *relative.begin() != L"..";
    }

    std::filesystem::path MakeNonConflictingAssetPath(
        const std::filesystem::path& destinationDirectory,
        const std::filesystem::path& source,
        std::error_code& error)
    {
        auto destination = destinationDirectory / source.filename();
        if (!std::filesystem::exists(destination, error)) return error ? std::filesystem::path{} : destination;
        if (error) return {};
        const auto stem = source.stem().wstring();
        const auto extension = source.extension().wstring();
        for (std::uint32_t suffix = 2; suffix != 0; ++suffix)
        {
            destination = destinationDirectory /
                (stem + L" (" + std::to_wstring(suffix) + L")" + extension);
            error.clear();
            if (!std::filesystem::exists(destination, error))
                return error ? std::filesystem::path{} : destination;
            if (error) return {};
        }
        return {};
    }

    bool CopyImportedAsset(const std::filesystem::path& source,
        const std::filesystem::path& destinationDirectory,
        std::wstring& errorMessage)
    {
        std::error_code error;
        if (!std::filesystem::is_regular_file(source, error) || error)
        {
            errorMessage = L"Source is not a readable regular file: " + source.wstring();
            return false;
        }
        std::filesystem::create_directories(destinationDirectory, error);
        if (error)
        {
            errorMessage = L"Could not create destination directory: " + destinationDirectory.wstring();
            return false;
        }
        const auto sourceCanonical = std::filesystem::weakly_canonical(source, error);
        if (error)
        {
            errorMessage = L"Could not resolve source path: " + source.wstring();
            return false;
        }
        const auto directoryCanonical = std::filesystem::weakly_canonical(destinationDirectory, error);
        if (error)
        {
            errorMessage = L"Could not resolve project Assets directory.";
            return false;
        }
        if (IsPathWithin(sourceCanonical, directoryCanonical))
        {
            errorMessage = L"Source is already inside the project Assets directory: " + source.wstring();
            return false;
        }

        const auto destination = MakeNonConflictingAssetPath(destinationDirectory, source, error);
        if (destination.empty())
        {
            errorMessage = L"Could not allocate a unique destination name for: " + source.wstring() +
                (error ? L" (filesystem error " + std::to_wstring(error.value()) + L")" : L"");
            return false;
        }
        if (!std::filesystem::copy_file(source, destination, std::filesystem::copy_options::none, error))
        {
            errorMessage = L"Could not copy: " + source.wstring() + L" (Windows error " + std::to_wstring(error.value()) + L")";
            return false;
        }
        return true;
    }

    bool RefreshImportedAssets(HWND window)
    {
        const auto* manifest = g_project.GetManifest();
        if (!manifest || !g_assets.Scan(g_project.GetRootDirectory(), manifest->assetDirectory))
        {
            MessageBoxW(window,
                L"Files were copied, but the project asset registry could not be refreshed. Reopen or rescan the project before relying on the Content Browser.",
                WindowTitle, MB_OK | MB_ICONERROR);
            return false;
        }
        if (!g_gameRuntime.IsPlaying())
            (void)g_gameRuntime.LoadProject(g_project.GetManifestPath());
        g_runtime.Resources().Clear();
        RefreshAssetPipeline();
        RefreshEditor(window);
        return true;
    }

    void RegisterValidatedRecording(HWND window, const std::filesystem::path& recordingPath)
    {
        if (!g_project.IsOpen())
        {
            MessageBoxW(window,
                L"The MP4 passed final validation, but no project is open. The recording remains at its output path and was not copied into a project library.",
                L"Validated Recording", MB_OK | MB_ICONINFORMATION);
            return;
        }
        const auto* manifest = g_project.GetManifest();
        if (!manifest) return;
        std::error_code error;
        if (!std::filesystem::is_regular_file(recordingPath, error) || error ||
            std::filesystem::file_size(recordingPath, error) == 0 || error)
        {
            MessageBoxW(window, L"The validated recording is no longer available at its output path.",
                L"Media Library Registration", MB_OK | MB_ICONERROR);
            return;
        }
        const auto assetsRoot = g_project.GetRootDirectory() / manifest->assetDirectory;
        const auto recordingCanonical = std::filesystem::weakly_canonical(recordingPath, error);
        if (error) return;
        const auto assetsCanonical = std::filesystem::weakly_canonical(assetsRoot, error);
        if (error)
        {
            MessageBoxW(window, L"The project Assets directory could not be resolved.",
                L"Media Library Registration", MB_OK | MB_ICONERROR);
            return;
        }

        if (!IsPathWithin(recordingCanonical, assetsCanonical))
        {
            std::wstring copyError;
            if (!CopyImportedAsset(recordingPath, assetsRoot, copyError))
            {
                MessageBoxW(window, copyError.c_str(), L"Media Library Registration", MB_OK | MB_ICONERROR);
                return;
            }
        }
        if (!RefreshImportedAssets(window)) return;
        MessageBoxW(window,
            L"The finalized and MP4-validated recording has been added to the project's asset library.",
            L"Media Library", MB_OK | MB_ICONINFORMATION);
    }

    void ImportAsset(HWND window)
    {
        if (!g_project.IsOpen())
        {
            MessageBoxW(window, L"Open a project before importing assets.", WindowTitle, MB_OK | MB_ICONINFORMATION);
            return;
        }
        const auto* manifest = g_project.GetManifest();
        if (!manifest) return;
        constexpr DWORD SelectionCapacity = 32768;
        std::vector<wchar_t> selection(SelectionCapacity, L'\0');
        constexpr wchar_t filter[] = L"All Files (*.*)\0*.*\0\0";
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = window;
        dialog.lpstrFilter = filter;
        dialog.lpstrFile = selection.data();
        dialog.nMaxFile = static_cast<DWORD>(selection.size());
        dialog.Flags = OFN_EXPLORER | OFN_ALLOWMULTISELECT | OFN_FILEMUSTEXIST |
            OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
        if (!GetOpenFileNameW(&dialog)) return;

        std::vector<std::filesystem::path> sources;
        const wchar_t* cursor = selection.data();
        const std::filesystem::path first(cursor);
        cursor += std::wcslen(cursor) + 1;
        if (*cursor == L'\0')
            sources.push_back(first);
        else
            while (*cursor != L'\0')
            {
                sources.push_back(first / cursor);
                cursor += std::wcslen(cursor) + 1;
            }

        const auto destinationDirectory = g_project.GetRootDirectory() / manifest->assetDirectory;
        std::size_t imported = 0;
        std::vector<std::wstring> errors;
        for (const auto& source : sources)
        {
            std::wstring error;
            if (CopyImportedAsset(source, destinationDirectory, error)) ++imported;
            else if (errors.size() < 8) errors.push_back(std::move(error));
        }
        if (imported > 0) RefreshImportedAssets(window);
        std::wstring summary = L"Imported " + std::to_wstring(imported) +
            L" of " + std::to_wstring(sources.size()) + L" selected file(s).";
        for (const auto& error : errors) summary += L"\r\n\r\n" + error;
        if (!errors.empty() || imported == 0)
            MessageBoxW(window, summary.c_str(), L"Asset Import Results", MB_OK | MB_ICONWARNING);
        else
            MessageBoxW(window, summary.c_str(), L"Asset Import Results", MB_OK | MB_ICONINFORMATION);
    }

    void ImportAssetFolder(HWND window)
    {
        if (!g_project.IsOpen())
        {
            MessageBoxW(window, L"Open a project before importing an asset folder.", WindowTitle, MB_OK | MB_ICONINFORMATION);
            return;
        }
        const auto* manifest = g_project.GetManifest();
        if (!manifest) return;

        BROWSEINFOW browse{};
        browse.hwndOwner = window;
        browse.lpszTitle = L"Select a folder to import into the project Assets directory";
        browse.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_EDITBOX;
        PIDLIST_ABSOLUTE selectedFolder = SHBrowseForFolderW(&browse);
        if (!selectedFolder) return;
        std::array<wchar_t, MAX_PATH> selectedPath{};
        const bool pathResolved = SHGetPathFromIDListW(selectedFolder, selectedPath.data()) != FALSE;
        CoTaskMemFree(selectedFolder);
        if (!pathResolved || selectedPath[0] == L'\0')
        {
            MessageBoxW(window, L"The selected folder path could not be resolved.", WindowTitle, MB_OK | MB_ICONERROR);
            return;
        }

        const std::filesystem::path sourceRoot(selectedPath.data());
        const auto destinationRoot = g_project.GetRootDirectory() / manifest->assetDirectory;
        std::error_code error;
        const auto sourceCanonical = std::filesystem::weakly_canonical(sourceRoot, error);
        if (error) return;
        const auto destinationCanonical = std::filesystem::weakly_canonical(destinationRoot, error);
        if (error)
        {
            MessageBoxW(window, L"The project Assets directory could not be resolved.", WindowTitle, MB_OK | MB_ICONERROR);
            return;
        }
        if (IsPathWithin(sourceCanonical, destinationCanonical) ||
            IsPathWithin(destinationCanonical, sourceCanonical))
        {
            MessageBoxW(window,
                L"The selected folder overlaps the project Assets directory. Choose a separate source folder to prevent recursive self-import.",
                L"Folder Import", MB_OK | MB_ICONWARNING);
            return;
        }

        std::size_t imported = 0;
        std::size_t skipped = 0;
        std::vector<std::wstring> errors;
        std::filesystem::recursive_directory_iterator iterator(
            sourceRoot, std::filesystem::directory_options::skip_permission_denied, error);
        const std::filesystem::recursive_directory_iterator end;
        if (error)
        {
            MessageBoxW(window, L"The selected folder could not be enumerated.", L"Folder Import", MB_OK | MB_ICONERROR);
            return;
        }
        for (; iterator != end; iterator.increment(error))
        {
            if (error)
            {
                ++skipped;
                if (errors.size() < 8) errors.push_back(L"Folder enumeration failed with filesystem error " + std::to_wstring(error.value()) + L".");
                error.clear();
                continue;
            }
            const auto& entry = *iterator;
            std::error_code entryError;
            if (entry.is_symlink(entryError))
            {
                if (entry.is_directory(entryError)) iterator.disable_recursion_pending();
                ++skipped;
                continue;
            }
            if (!entry.is_regular_file(entryError) || entryError) continue;

            const auto relative = std::filesystem::relative(entry.path(), sourceRoot, entryError);
            if (entryError || relative.empty() || *relative.begin() == L"..")
            {
                ++skipped;
                continue;
            }
            const auto targetDirectory = (destinationRoot / relative).parent_path();
            std::wstring copyError;
            if (CopyImportedAsset(entry.path(), targetDirectory, copyError)) ++imported;
            else
            {
                ++skipped;
                if (errors.size() < 8) errors.push_back(std::move(copyError));
            }
        }
        if (imported > 0) RefreshImportedAssets(window);
        std::wstring summary = L"Imported " + std::to_wstring(imported) +
            L" file(s); skipped or failed: " + std::to_wstring(skipped) + L".";
        for (const auto& item : errors) summary += L"\r\n\r\n" + item;
        MessageBoxW(window, summary.c_str(), L"Folder Import Results",
            skipped == 0 ? MB_OK | MB_ICONINFORMATION : MB_OK | MB_ICONWARNING);
    }
    void SaveScene(HWND window)
    {
        if (!g_project.IsOpen())
        {
            MessageBoxW(window, L"Create or open a project before saving scenes.", WindowTitle, MB_OK | MB_ICONINFORMATION);
            return;
        }
        if (g_scenes.SaveCurrentScene())
        {
            GPlatform::Project::ProjectRecoveryService::DiscardScene(g_project.GetRootDirectory());
            return;
        }

        constexpr wchar_t filter[] = L"GPlatform Scene (*.gscene)\0*.gscene\0All Files (*.*)\0*.*\0\0";
        const auto path = ChooseFile(window, true, filter, L"gscene");
        if (path.empty()) return;
        if (!g_scenes.SaveCurrentSceneAs(path))
            MessageBoxW(window, L"Scene could not be saved.", WindowTitle, MB_OK | MB_ICONERROR);
        else
            GPlatform::Project::ProjectRecoveryService::DiscardScene(g_project.GetRootDirectory());
    }

    BOOL CALLBACK ApplyThemeToThreadWindow(HWND window, LPARAM) noexcept
    {
        GPlatform::Editor::ThemeManager::Instance().ApplyToWindow(window);
        return TRUE;
    }

    void ApplyThemeToOpenWindows(HWND)
    {
        EnumThreadWindows(GetCurrentThreadId(), ApplyThemeToThreadWindow, 0);
    }

    void ApplyMenuTheme(HWND window)
    {
        HMENU menu = GetMenu(window);
        if (!menu) return;
        MENUINFO info{};
        info.cbSize = sizeof(info);
        info.fMask = MIM_BACKGROUND;
        info.hbrBack = GPlatform::Editor::ThemeManager::Instance().MenuBrush();
        SetMenuInfo(menu, &info);
        for (int index = 0; index < GetMenuItemCount(menu); ++index)
            if (HMENU popup = GetSubMenu(menu, index)) SetMenuInfo(popup, &info);
        DrawMenuBar(window);
    }

    HMENU CreateEditorMenu()
    {
        HMENU menu = CreateMenu();
        HMENU file = CreatePopupMenu();
        AppendMenuW(file, MF_STRING, CommandNewProject, L"New Project...");
        AppendMenuW(file, MF_STRING, CommandOpenProject, L"Open Project...");
        AppendMenuW(file, MF_STRING, CommandSaveProject, L"Save Project");
        AppendMenuW(file, MF_STRING, CommandExportProject, L"Export Project Package...");
        AppendMenuW(file, MF_STRING, CommandCancelExport, L"Cancel Active Export");
        AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(file, MF_STRING, CommandExtractPackageAndroid, L"Extract Project Package to Android Workspace...");
        AppendMenuW(file, MF_STRING, CommandComposeAndroidManifest, L"Compose Android Export Manifest...");
        AppendMenuW(file, MF_STRING, CommandGenerateAndroidProject, L"Generate Android Gradle Project...");
        AppendMenuW(file, MF_STRING, CommandOpenAndroidProject, L"Open Android Project in Android Studio...");
        AppendMenuW(file, MF_STRING, CommandCancelAndroidProcess, L"Cancel Android Export Process");
        AppendMenuW(file, MF_STRING, CommandOpenAndroidPerformanceAnalyzer, L"Android Devices & Performance Analysis...");
        AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(file, MF_STRING, CommandNewScene, L"New Scene");
        AppendMenuW(file, MF_STRING, CommandOpenScene, L"Open Scene...");
        AppendMenuW(file, MF_STRING, CommandSaveScene, L"Save Scene");
        AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(file, MF_STRING, CommandImportAsset, L"Import Files...");
        AppendMenuW(file, MF_STRING, CommandImportFolder, L"Import Folder...");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(file), L"File");

        HMENU edit = CreatePopupMenu();
        AppendMenuW(edit, MF_STRING, CommandUndo, L"Undo\tCtrl+Z");
        AppendMenuW(edit, MF_STRING, CommandRedo, L"Redo\tCtrl+Y");
        AppendMenuW(edit, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(edit, MF_STRING, CommandSaveProject, L"Save Project");
        AppendMenuW(edit, MF_STRING, CommandSaveScene, L"Save Scene");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(edit), L"Edit");

        HMENU create = CreatePopupMenu();
        AppendMenuW(create, MF_STRING, CommandAddEntity, L"Create Entity");
        AppendMenuW(create, MF_STRING, CommandDeleteEntity, L"Delete Selected Entity");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(create), L"Create");

        HMENU timeline = CreatePopupMenu();
        AppendMenuW(timeline, MF_STRING, CommandNewTimeline, L"New Timeline");
        AppendMenuW(timeline, MF_STRING, CommandOpenTimeline, L"Open Timeline...");
        AppendMenuW(timeline, MF_STRING, CommandSaveTimeline, L"Save Timeline");
        AppendMenuW(timeline, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(timeline, MF_STRING, CommandAddVideoTrack, L"Add Video Track");
        AppendMenuW(timeline, MF_STRING, CommandAddAudioTrack, L"Add Audio Track");
        AppendMenuW(timeline, MF_STRING, CommandAddTimelineClip, L"Add Media Clip at End...");
        AppendMenuW(timeline, MF_STRING, CommandTimelineInsertEdit, L"Insert Media at Playhead (Insert Edit)...");
        AppendMenuW(timeline, MF_STRING, CommandTimelineOverwriteEdit, L"Overwrite Media at Playhead...");
        AppendMenuW(timeline, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(timeline, MF_STRING, CommandTimelineSplitSelected, L"Split Selected Clip at Playhead");
        AppendMenuW(timeline, MF_STRING, CommandTimelineTrimStartAtPlayhead, L"Ripple Trim Start to Playhead");
        AppendMenuW(timeline, MF_STRING, CommandTimelineTrimEndAtPlayhead, L"Ripple Trim End at Playhead");
        AppendMenuW(timeline, MF_STRING, CommandTimelineDeleteSelected, L"Delete Selected Clip");
        AppendMenuW(timeline, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(timeline, MF_STRING, CommandTimelineUndo, L"Undo Timeline Edit");
        AppendMenuW(timeline, MF_STRING, CommandTimelineRedo, L"Redo Timeline Edit");
        AppendMenuW(timeline, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(timeline, MF_STRING, CommandTimelinePlay, L"Play");
        AppendMenuW(timeline, MF_STRING, CommandTimelinePause, L"Pause");
        AppendMenuW(timeline, MF_STRING, CommandTimelineStop, L"Stop");
        AppendMenuW(timeline, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(timeline, MF_STRING, CommandShowTimelinePanel, L"Show Timeline Panel");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(timeline), L"Timeline");

        HMENU game = CreatePopupMenu();
        AppendMenuW(game, MF_STRING, 4401, L"Apply Game Description");
        AppendMenuW(game, MF_STRING, 4402, L"Clear Game Description");
        AppendMenuW(game, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(game, MF_STRING, CommandPlayGame, L"Play");
        AppendMenuW(game, MF_STRING, CommandStopGame, L"Stop");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(game), L"Game");

        HMENU window = CreatePopupMenu();
        AppendMenuW(window, MF_STRING, CommandAudioEditor, L"Audio Editor");
        AppendMenuW(window, MF_STRING, CommandCreatorStudio, L"Creator Studio");
        AppendMenuW(window, MF_STRING, CommandLogViewer, L"Log Viewer");
        AppendMenuW(window, MF_STRING, CommandWorldEditor, L"World Editor");
        AppendMenuW(window, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(window, MF_STRING, CommandResetLayout, L"Reset Workspace Layout");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(window), L"Window");

        HMENU appearance = CreatePopupMenu();
        AppendMenuW(appearance, MF_STRING, CommandThemeDesigner, L"Theme Designer...");
        AppendMenuW(appearance, MF_STRING, CommandThemeProfiles, L"Manage Theme Profiles...");
        AppendMenuW(appearance, MF_STRING, CommandThemeReset, L"Reset Theme to Defaults");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(appearance), L"Appearance");

        HMENU help = CreatePopupMenu();
        AppendMenuW(help, MF_STRING, CommandAbout, L"About GPlatform");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(help), L"Help");

        MENUINFO menuInfo{};
        menuInfo.cbSize = sizeof(menuInfo);
        menuInfo.fMask = MIM_BACKGROUND;
        menuInfo.hbrBack = GPlatform::Editor::ThemeManager::Instance().MenuBrush();
        SetMenuInfo(menu, &menuInfo);
        for (int index = 0; index < GetMenuItemCount(menu); ++index)
            if (HMENU popup = GetSubMenu(menu, index)) SetMenuInfo(popup, &menuInfo);
        return menu;
    }

    LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        // These focus/activation notifications are sent synchronously rather
        // than queued, so handle them at the window procedure boundary.
        if (message == WM_KILLFOCUS || message == WM_ACTIVATEAPP)
            g_input.ProcessWin32Message(message, wParam, lParam);
        if (message == WM_ACTIVATEAPP)
            (void)g_gameRuntime.Audio().SetInterruptionActive(
                GPlatform::Audio::AudioInterruptionReason::ApplicationFocusLost, wParam == FALSE);
        if (message == WM_POWERBROADCAST)
        {
            if (wParam == PBT_APMSUSPEND)
                (void)g_gameRuntime.Audio().SetInterruptionActive(
                    GPlatform::Audio::AudioInterruptionReason::SystemSuspended, true);
            else if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND)
                (void)g_gameRuntime.Audio().SetInterruptionActive(
                    GPlatform::Audio::AudioInterruptionReason::SystemSuspended, false);
        }

        switch (message)
        {
        case GPlatform::Editor::ThemeDesignerThemeChangedMessage:
            if (g_timelineCanvas) InvalidateRect(g_timelineCanvas, nullptr, FALSE);
            if (g_timelineWindow) InvalidateRect(g_timelineWindow, nullptr, FALSE);
            return 0;
        case WM_ERASEBKGND:
        {
            RECT client{};
            GetClientRect(window, &client);
            FillRect(reinterpret_cast<HDC>(wParam), &client,
                GPlatform::Editor::ThemeManager::Instance().WindowBrush());
            return TRUE;
        }
        case WM_CREATE:
        {
            const auto instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(window, GWLP_HINSTANCE));
            if (!g_panels.Create(window, instance))
            {
                MessageBoxW(window, L"Editor panels could not be initialized.", WindowTitle, MB_OK | MB_ICONERROR);
                return -1;
            }
            g_mainWindow = window;
            GPlatform::Editor::GetThemeChangeDispatcher().Subscribe(window,
                [](HWND root, const GPlatform::Editor::ThemeChangeSet&) {
                    GPlatform::Editor::ThemeManager::Instance().ApplyToWindow(root);
                    RECT client{};
                    if (GetClientRect(root, &client))
                        SendMessageW(root, WM_SIZE, SIZE_RESTORED,
                            MAKELPARAM(client.right - client.left, client.bottom - client.top));
                    InvalidateRect(root, nullptr, FALSE);
                });
            GPlatform::Editor::ThemeManager::Instance().ApplyToWindow(window);
            g_panels.SetRuntime(&g_gameRuntime);
            g_input.SetActiveContext(GPlatform::Input::InputContext::Editor);
            g_lastFrameTime = std::chrono::steady_clock::now();
            g_panels.SetVSync(g_runtime.Config().GetBool("renderer.vsync", true));
            g_lastAutoSaveTick = GetTickCount64();
            g_panels.RefreshHierarchy(g_scenes.GetCurrentScene());
            SetTimer(window, 1, 35, nullptr);
            return 0;
        }
        case WM_GETMINMAXINFO:
        {
            auto* limits = reinterpret_cast<MINMAXINFO*>(lParam);
            const auto& metrics = GPlatform::Editor::ThemeManager::Instance().Metrics();
            limits->ptMinTrackSize.x = metrics.hierarchyWidth + metrics.runtimeWidth +
                metrics.inspectorWidth + 260 + metrics.margin * 5;
            limits->ptMinTrackSize.y = (std::max)(760,
                metrics.sponsorHeight + metrics.promptHeight + metrics.showcaseHeight + 240 + metrics.margin * 5);
            return 0;
        }
        case WM_TIMER:
            if (wParam == 4)
            {
                if (!g_androidPackageExtractionDone.load(std::memory_order_acquire)) return 0;
                KillTimer(window, 4);
                if (g_androidPackageExtractionWorker.joinable()) g_androidPackageExtractionWorker.join();
                if (g_androidPackageExtractionSucceeded.load(std::memory_order_relaxed))
                    MessageBoxW(window, L"Project package was extracted and its embedded manifest integrity was verified. Continue by composing the Android export manifest.", L"GPlatform Android Export", MB_OK | MB_ICONINFORMATION);
                else
                {
                    const auto error = Utf8ToWide(g_androidPackageExtractionError);
                    MessageBoxW(window, error.empty() ? L"Project package extraction failed." : error.c_str(), L"GPlatform Android Export", MB_OK | MB_ICONERROR);
                }
                return 0;
            }
            if (wParam == 3)
            {
                DWORD exitCode = 0;
                const auto state = g_androidExportProcess.Poll(&exitCode);
                if (state == GPlatform::Editor::AndroidExportProcessState::Running) return 0;
                KillTimer(window, 3);
                if (state == GPlatform::Editor::AndroidExportProcessState::Succeeded)
                {
                    const std::wstring message = L"Android export step completed. Diagnostics: " + g_androidExportProcess.LogPath().wstring();
                    MessageBoxW(window, message.c_str(), L"GPlatform Android Export", MB_OK | MB_ICONINFORMATION);
                }
                else if (state == GPlatform::Editor::AndroidExportProcessState::Failed)
                {
                    const std::wstring message = L"Android export step failed (exit code " + std::to_wstring(exitCode) + L"). Diagnostics: " + g_androidExportProcess.LogPath().wstring();
                    MessageBoxW(window, message.c_str(), L"GPlatform Android Export", MB_OK | MB_ICONERROR);
                }
                return 0;
            }
            if (wParam == 2)
            {
                const auto exportState = g_projectExportService.Snapshot();
                if (exportState.status == GPlatform::Project::ExportJobStatus::Completed ||
                    exportState.status == GPlatform::Project::ExportJobStatus::Failed ||
                    exportState.status == GPlatform::Project::ExportJobStatus::Cancelled)
                {
                    KillTimer(window, 2);
                    if (g_exportNotificationPending)
                    {
                        g_exportNotificationPending = false;
                        const bool succeeded = exportState.status == GPlatform::Project::ExportJobStatus::Completed;
                        const std::wstring detail = succeeded
                            ? L"Package, dependency manifest, and export report were published.\\r\\n" +
                                exportState.packagePath.wstring() + L"\\r\\n" +
                                exportState.manifestPath.wstring() + L"\\r\\n" +
                                exportState.reportPath.wstring()
                            : Utf8ToWide(exportState.error);
                        MessageBoxW(window, detail.c_str(), L"GPlatform Export",
                            MB_OK | (succeeded ? MB_ICONINFORMATION : MB_ICONERROR));
                    }
                }
                return 0;
            }
            if (wParam == 1)
            {
                g_runtime.BeginFrame();
                if (g_asyncSceneLoader)
                {
                    (void)g_asyncSceneLoader->Pump(g_scenes, 1);
                    if (g_activeSceneLoadRequest != 0)
                    {
                        GPlatform::Scene::AsyncSceneLoadStatus loadStatus;
                        if (g_asyncSceneLoader->GetStatus(g_activeSceneLoadRequest, loadStatus))
                        {
                            if (loadStatus.state == GPlatform::Scene::AsyncSceneLoadState::Active)
                            {
                                (void)g_asyncSceneLoader->Forget(g_activeSceneLoadRequest);
                                g_activeSceneLoadRequest = 0;
                            }
                            else if (loadStatus.state == GPlatform::Scene::AsyncSceneLoadState::Failed)
                            {
                                const std::wstring detail(loadStatus.error.begin(), loadStatus.error.end());
                                MessageBoxW(window, (L"Scene could not be loaded: " + detail).c_str(),
                                    WindowTitle, MB_OK | MB_ICONERROR);
                                (void)g_asyncSceneLoader->Forget(g_activeSceneLoadRequest);
                                g_activeSceneLoadRequest = 0;
                            }
                            else if (loadStatus.state == GPlatform::Scene::AsyncSceneLoadState::Cancelled)
                            {
                                (void)g_asyncSceneLoader->Forget(g_activeSceneLoadRequest);
                                g_activeSceneLoadRequest = 0;
                            }
                        }
                    }
                }
                const auto frameTime = std::chrono::steady_clock::now();
                const double frameDelta = std::chrono::duration<double>(frameTime - g_lastFrameTime).count();
                g_lastFrameTime = frameTime;
                auto* scheduledScene = g_gameRuntime.IsPlaying()
                    ? g_gameRuntime.GetRuntimeScene() : g_scenes.GetCurrentScene();
                const auto scheduledCount = g_panels.PumpScheduledCommands(scheduledScene);
                if (scheduledCount > 0 && !g_gameRuntime.IsPlaying())
                    g_panels.RefreshHierarchy(scheduledScene);
                RECT client{};
                GetClientRect(window, &client);
                g_panels.AdvanceSponsorTicker(client.right - client.left);
                if (g_gameRuntime.IsPlaying())
                {
                    (void)g_gameRuntime.Tick(frameDelta, [&](double)
                    {
                        g_panels.RenderViewport(g_gameRuntime.GetRuntimeScene());
                    });
                }
                else
                {
                    if (g_timelinePlayback) (void)g_timelinePlayback->Update();
                    RefreshTimelinePanel();
                    g_panels.RenderViewport(g_scenes.GetCurrentScene());
                    g_input.EndFrame();
                }
                const ULONGLONG now = GetTickCount64();
                const auto interval = static_cast<ULONGLONG>((std::max)(1,
                    g_runtime.Config().GetInt("editor.auto_save_interval_seconds", 120))) * 1000ULL;
                auto* activeScene = g_scenes.GetCurrentScene();
                if (g_runtime.Config().GetBool("editor.auto_save", false) && g_project.IsOpen() &&
                    now - g_lastAutoSaveTick >= interval)
                {
                    if (activeScene && activeScene->dirty &&
                        GPlatform::Project::ProjectRecoveryService::SaveSceneSnapshot(
                            g_project.GetRootDirectory(), *activeScene))
                        GPlatform::Core::Logger::Write(GPlatform::Core::LogLevel::Info, L"Scene recovery snapshot auto-saved.");
                    if (g_timeline && g_projectAutoSave.SaveIfChanged(g_project.GetRootDirectory(), *g_timeline))
                        GPlatform::Core::Logger::Write(GPlatform::Core::LogLevel::Info, L"Timeline recovery snapshot auto-saved.");
                    if (const auto* activeManifest = g_project.GetManifest())
                        (void)GPlatform::Project::ProjectRecoveryService::RefreshAssetIndex(
                            g_project.GetRootDirectory(), activeManifest->assetDirectory, g_assets);
                    g_lastAutoSaveTick = now;
                }
                return 0;
            }
            break;
        case WM_MOUSEMOVE:
            if (g_timelineAssetDragActive && GetCapture() == window)
            {
                POINT cursor{}; GetCursorPos(&cursor);
                RECT target{};
                SetCursor(LoadCursorW(nullptr, g_timelineCanvas && GetWindowRect(g_timelineCanvas, &target) &&
                    PtInRect(&target, cursor) ? IDC_CROSS : IDC_NO));
                return 0;
            }
            break;
        case WM_LBUTTONUP:
            if (g_timelineAssetDragActive && GetCapture() == window)
            {
                POINT cursor{}; GetCursorPos(&cursor);
                g_timelineAssetDragActive = false;
                ReleaseCapture();
                const bool inserted = CommitTimelineAssetDrop(window, cursor);
                g_timelineAssetDragId.clear();
                if (!inserted && g_timelineStatus)
                    SetWindowTextW(g_timelineStatus, L"Drop rejected: choose a matching unlocked track and a registered media asset with valid duration metadata.");
                return 0;
            }
            break;
        case WM_CAPTURECHANGED:
            if (g_timelineAssetDragActive && reinterpret_cast<HWND>(lParam) != window)
            {
                g_timelineAssetDragActive = false;
                g_timelineAssetDragId.clear();
            }
            break;
        case WM_CTLCOLORMSGBOX:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSCROLLBAR:
        case WM_CTLCOLORSTATIC:
            return reinterpret_cast<LRESULT>(GPlatform::Editor::ThemeManager::Instance().HandleColorMessage(message, wParam, lParam));
        case WM_DRAWITEM:
            if (GPlatform::Editor::ThemeManager::Instance().DrawButton(
                reinterpret_cast<const DRAWITEMSTRUCT*>(lParam))) return TRUE;
            break;
        case WM_SIZE:
        {
            RECT client{};
            GetClientRect(window, &client);
            g_panels.Layout(client);
            return 0;
        }
        case WM_KEYDOWN:
            if ((GetKeyState(VK_CONTROL) & 0x8000) != 0)
            {
                wchar_t focusClass[32]{};
                const HWND focus = GetFocus();
                if (focus && GetClassNameW(focus, focusClass, static_cast<int>(std::size(focusClass))) > 0 &&
                    _wcsicmp(focusClass, L"Edit") == 0) break;
                if (focus == g_timelineList)
                {
                    if (wParam == 'Z' && g_timeline && g_timeline->Undo())
                    { (void)SaveTimeline(window); RefreshTimelinePanel(); return 0; }
                    if (wParam == 'Y' && g_timeline && g_timeline->Redo())
                    { (void)SaveTimeline(window); RefreshTimelinePanel(); return 0; }
                }
                if (wParam == 'Z') { (void)g_panels.Undo(g_scenes.GetCurrentScene()); return 0; }
                if (wParam == 'Y') { (void)g_panels.Redo(g_scenes.GetCurrentScene()); return 0; }
            }
            break;
        case WM_COMMAND:
        {
            switch (LOWORD(wParam))
            {
            case CommandThemeDesigner:
            case CommandThemeSettings:
            {
                if (GPlatform::Editor::ThemeDesigner::Show(window, GetThemeConfigPath()))
                {
                    if (g_themeRepository && !g_themeRepository->SaveActiveProfile())
                        GPlatform::Core::Logger::Write(GPlatform::Core::LogLevel::Error,
                            L"Active theme profile could not be saved after Theme Designer commit.");
                    ApplyThemeToOpenWindows(window);
                    ApplyMenuTheme(window);
                }
                return 0;
            }
            case CommandWidgetInspector:
            {
                if (GPlatform::Editor::ThemeDesigner::Show(window, GetThemeConfigPath()))
                {
                    if (g_themeRepository) (void)g_themeRepository->SaveActiveProfile();
                    ApplyThemeToOpenWindows(window);
                    ApplyMenuTheme(window);
                }
                return 0;
            }
            case CommandThemeProfiles:
            {
                if (g_themeRepository &&
                    GPlatform::Editor::ShowThemeProfilesDialog(window, *g_themeRepository))
                {
                    ApplyThemeToOpenWindows(window);
                    ApplyMenuTheme(window);
                }
                return 0;
            }
            case CommandThemeReset:
            {
                auto& theme = GPlatform::Editor::ThemeManager::Instance();
                theme.Reset();
                if (g_themeRepository) (void)g_themeRepository->SaveActiveProfile();
                else (void)theme.Save(GetThemeConfigPath());
                ApplyThemeToOpenWindows(window);
                ApplyMenuTheme(window);
                return 0;
            }
            case CommandWorldEditor:
                (void)GPlatform::Editor::ShowWorldEditorWindow(window, reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(window, GWLP_HINSTANCE)), &g_scenes, [&]() { if (auto* scene = g_scenes.GetCurrentScene()) { g_panels.RefreshHierarchy(scene); g_panels.RenderViewport(scene); } });
                return 0;
            case CommandNewProject:
                if (g_gameRuntime.IsPlaying()) g_gameRuntime.Stop();
                NewProject(window); return 0;
            case CommandOpenProject:
                if (g_gameRuntime.IsPlaying()) g_gameRuntime.Stop();
                OpenProject(window); return 0;
            case CommandSaveProject: SaveProject(window); return 0;
            case CommandExportProject: ExportProjectPackage(window); return 0;
            case CommandCancelExport:
                g_projectExportService.Cancel();
                return 0;
            case CommandExtractPackageAndroid: ExtractProjectPackageForAndroid(window); return 0;
            case CommandComposeAndroidManifest: ComposeAndroidExportManifest(window); return 0;
            case CommandGenerateAndroidProject: GenerateAndroidGradleProject(window); return 0;
            case CommandOpenAndroidProject: OpenAndroidProjectInStudio(window); return 0;
            case CommandCancelAndroidProcess: CancelAndroidExportStep(window); return 0;
            case CommandOpenAndroidPerformanceAnalyzer: OpenAndroidPerformanceAnalyzer(window); return 0;
            case CommandNewTimeline:
                if (g_timeline && !g_timelinePath.empty())
                    (void)GPlatform::Timeline::TimelineSerializer::Save(*g_timeline, g_timelinePath);
                (void)CreateTimelineSession(window, false);
                return 0;
            case CommandOpenTimeline: OpenTimeline(window); return 0;
            case CommandSaveTimeline: (void)SaveTimeline(window); return 0;
            case CommandAddVideoTrack: AddTimelineTrack(window, GPlatform::Timeline::TrackType::Video); return 0;
            case CommandAddAudioTrack: AddTimelineTrack(window, GPlatform::Timeline::TrackType::Audio); return 0;
            case CommandAddTimelineClip: AddTimelineClip(window); return 0;
            case CommandTimelineInsertEdit: AddTimelineClip(window, true, false); return 0;
            case CommandTimelineOverwriteEdit: AddTimelineClip(window, false, true); return 0;
            case CommandTimelineSplitSelected: SplitSelectedTimelineClip(window); return 0;
            case CommandTimelineTrimStartAtPlayhead: RippleTrimSelectedTimelineClip(window, true); return 0;
            case CommandTimelineTrimEndAtPlayhead: RippleTrimSelectedTimelineClip(window, false); return 0;
            case CommandTimelineDeleteSelected: DeleteSelectedTimelineClip(window); return 0;
            case CommandTimelineUndo:
                if (g_timeline && g_timeline->Undo()) { (void)SaveTimeline(window); RefreshTimelinePanel(); }
                return 0;
            case CommandTimelineRedo:
                if (g_timeline && g_timeline->Redo()) { (void)SaveTimeline(window); RefreshTimelinePanel(); }
                return 0;
            case CommandTimelineBlade:
                g_timelineBladeMode = !g_timelineBladeMode;
                if (g_timelineCanvas) SetCursor(LoadCursorW(nullptr, g_timelineBladeMode ? IDC_CROSS : IDC_ARROW));
                return 0;
            case CommandTimelineRollTool:
                g_timelineCanvasEditTool = g_timelineCanvasEditTool == TimelineCanvasEditTool::Roll
                    ? TimelineCanvasEditTool::Standard : TimelineCanvasEditTool::Roll;
                if (g_timelineWindow) SetWindowTextW(GetDlgItem(g_timelineWindow, CommandTimelineRollTool),
                    g_timelineCanvasEditTool == TimelineCanvasEditTool::Roll ? L"Roll *" : L"Roll");
                return 0;
            case CommandTimelineSlipTool:
                g_timelineCanvasEditTool = g_timelineCanvasEditTool == TimelineCanvasEditTool::Slip
                    ? TimelineCanvasEditTool::Standard : TimelineCanvasEditTool::Slip;
                if (g_timelineWindow) SetWindowTextW(GetDlgItem(g_timelineWindow, CommandTimelineSlipTool),
                    g_timelineCanvasEditTool == TimelineCanvasEditTool::Slip ? L"Slip *" : L"Slip");
                return 0;
            case CommandTimelineSlideTool:
                g_timelineCanvasEditTool = g_timelineCanvasEditTool == TimelineCanvasEditTool::Slide
                    ? TimelineCanvasEditTool::Standard : TimelineCanvasEditTool::Slide;
                if (g_timelineWindow) SetWindowTextW(GetDlgItem(g_timelineWindow, CommandTimelineSlideTool),
                    g_timelineCanvasEditTool == TimelineCanvasEditTool::Slide ? L"Slide *" : L"Slide");
                return 0;
            case CommandTimelinePlay:
                if (g_gameRuntime.IsPlaying())
                    MessageBoxW(window, L"Stop Game Play mode before starting Timeline playback.", WindowTitle, MB_OK | MB_ICONINFORMATION);
                else if (!g_timeline)
                    MessageBoxW(window, L"Create or open a Timeline first.", WindowTitle, MB_OK | MB_ICONINFORMATION);
                else if (InitializeTimelinePlayback(window) && !g_timelinePlayback->Play())
                    MessageBoxW(window, L"Timeline playback could not start. Check the Timeline range.", WindowTitle, MB_OK | MB_ICONERROR);
                return 0;
            case CommandTimelinePause:
                if (g_timelinePlayback)
                {
                    g_timelinePlayback->Pause();
                    (void)g_timelinePlayback->Update();
                }
                return 0;
            case CommandTimelineStop:
                if (g_timelinePlayback)
                {
                    g_timelinePlayback->Stop();
                    (void)g_timelinePlayback->Update();
                }
                return 0;
            case CommandShowTimelinePanel:
                if (!g_timeline) (void)CreateTimelineSession(window, true);
                if (g_timeline) ShowTimelinePanel(window);
                return 0;
            case CommandUndo: (void)g_panels.Undo(g_scenes.GetCurrentScene()); return 0;
            case CommandRedo: (void)g_panels.Redo(g_scenes.GetCurrentScene()); return 0;
            case CommandLogViewer:
            {
                const auto instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(window, GWLP_HINSTANCE));
                if (!GPlatform::Editor::ShowLogViewerWindow(window, instance))
                    MessageBoxW(window, L"Log Viewer could not be initialized or connected to the logger.", WindowTitle, MB_OK | MB_ICONERROR);
                return 0;
            }
            case CommandAudioEditor:
            {
                const auto instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(window, GWLP_HINSTANCE));
                (void)GPlatform::Editor::ShowAudioEditorWindow(window, instance, g_gameRuntime, g_assets, g_project.GetRootDirectory());
                return 0;
            }
            case CommandCreatorStudio:
            {
                const auto instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(window, GWLP_HINSTANCE));
                if (!GPlatform::Editor::ShowCreatorStudioWindow(window, instance,
                    [window](const std::filesystem::path& recordingPath)
                    {
                        RegisterValidatedRecording(window, recordingPath);
                    }))
                    MessageBoxW(window, L"Creator Studio could not be opened.", WindowTitle, MB_OK | MB_ICONERROR);
                return 0;
            }
            case CommandResetLayout:
            {
                RECT client{};
                GetClientRect(window, &client);
                g_panels.Layout(client);
                return 0;
            }
            case CommandAbout:
                MessageBoxW(window, L"GPlatform\nProfessional 3D Game Development Environment\nVersion " GPLATFORM_VERSION,
                    L"About GPlatform", MB_OK | MB_ICONINFORMATION);
                return 0;
            case CommandNewScene:
                if (g_gameRuntime.IsPlaying()) g_gameRuntime.Stop();
                CancelPendingSceneLoad();
                (void)g_scenes.NewScene();
                RefreshEditor(window);
                return 0;
            case CommandOpenScene:
            {
                if (g_gameRuntime.IsPlaying()) g_gameRuntime.Stop();
                constexpr wchar_t filter[] = L"GPlatform Scene (*.gscene)\0*.gscene\0All Files (*.*)\0*.*\0\0";
                const auto path = ChooseFile(window, false, filter, L"gscene");
                if (!path.empty())
                {
                    CancelPendingSceneLoad();
                    try
                    {
                        if (g_asyncSceneLoader)
                            g_activeSceneLoadRequest = g_asyncSceneLoader->Request(path);
                        else
                            MessageBoxW(window, L"Background scene loading is not initialized.", WindowTitle, MB_OK | MB_ICONERROR);
                    }
                    catch (const std::exception& exception)
                    {
                        const std::string message(exception.what());
                        const std::wstring detail(message.begin(), message.end());
                        MessageBoxW(window, (L"Scene load could not be queued: " + detail).c_str(), WindowTitle, MB_OK | MB_ICONERROR);
                    }
                }
                RefreshEditor(window);
                return 0;
            }
            case CommandSaveScene:
                if (g_gameRuntime.IsPlaying()) return 0;
                SaveScene(window); return 0;
            case CommandImportAsset: ImportAsset(window); return 0;
            case CommandImportFolder: ImportAssetFolder(window); return 0;
            case CommandPlayGame:
            {
                if (g_activeSceneLoadRequest != 0)
                {
                    MessageBoxW(window, L"Wait for the pending scene load to finish before starting Play mode.",
                        WindowTitle, MB_OK | MB_ICONINFORMATION);
                    return 0;
                }
                if (g_timelinePlayback)
                {
                    g_timelinePlayback->Pause();
                    (void)g_timelinePlayback->Update();
                }
                GPlatform::Editor::StopAudioEditorPreview();
                g_panels.StopAudioPreview();
                if (g_gameRuntime.IsPlaying()) return 0;
                if (!g_scenes.GetCurrentScene())
                {
                    MessageBoxW(window, L"Create or open a scene before starting Play mode.", WindowTitle, MB_OK | MB_ICONINFORMATION);
                    return 0;
                }
                if (!g_gameRuntime.Start(g_scenes.GetCurrentScene(), g_input))
                    MessageBoxW(window, L"The runtime scene could not be created from the editor scene.", WindowTitle, MB_OK | MB_ICONERROR);
                else
                {
                    SetWindowTextW(window, L"Play - GPlatform");
                    InvalidateRect(window, nullptr, TRUE);
                }
                return 0;
            }
            case CommandStopGame:
                if (g_gameRuntime.IsPlaying())
                {
                    g_gameRuntime.Stop();
                    UpdateWindowTitle(window);
                    RefreshEditor(window);
                }
                return 0;
            case CommandAddEntity:
            {
                if (g_gameRuntime.IsPlaying()) return 0;
                auto* scene = g_scenes.GetCurrentScene();
                if (scene)
                {
                    (void)scene->world.CreateEntity("Entity");
                    scene->dirty = true;
                    RefreshEditor(window);
                }
                return 0;
            }
            case CommandDeleteEntity:
            {
                if (g_gameRuntime.IsPlaying()) return 0;
                auto* scene = g_scenes.GetCurrentScene();
                if (scene && g_panels.GetSelectedEntity() != 0)
                {
                    (void)scene->world.DestroyEntity(g_panels.GetSelectedEntity());
                    scene->dirty = true;
                    RefreshEditor(window);
                }
                return 0;
            }
            default:
                if (g_gameRuntime.IsPlaying())
                {
                    (void)g_panels.HandleCommand(wParam, lParam, g_gameRuntime.GetRuntimeScene(), nullptr);
                    return 0;
                }
                if (g_panels.HandleCommand(wParam, lParam, g_scenes.GetCurrentScene(), &g_runtime.FrameMemory()))
                    RefreshEditor(window);
                return 0;
            }
        }
        case WM_NOTIFY:
            if (const auto* notification = reinterpret_cast<const NMHDR*>(lParam);
                notification && notification->code == NM_CUSTOMDRAW)
                return GPlatform::Editor::ThemeManager::Instance().HandleCustomDraw(notification);
            if (g_panels.HandleNotify(reinterpret_cast<const NMHDR*>(lParam),
                g_gameRuntime.IsPlaying() ? g_gameRuntime.GetRuntimeScene() : g_scenes.GetCurrentScene()))
            {
                if (auto dragAsset = g_panels.TakeTimelineDragAsset(); dragAsset &&
                    !g_gameRuntime.IsPlaying() && g_timeline && g_timelineCanvas)
                {
                    g_timelineAssetDragId = std::move(*dragAsset);
                    g_timelineAssetDragActive = true;
                    SetCapture(window);
                    SetCursor(LoadCursorW(nullptr, IDC_CROSS));
                }
                RefreshEditor(window);
                return 0;
            }
            break;
        case WM_DESTROY:
        {
            GPlatform::Editor::GetThemeChangeDispatcher().Unsubscribe(window);
            GPlatform::Editor::ThemeManager::Instance().ClearRootIdentity(window);
            if (g_themeRepository && !g_themeRepository->SaveActiveProfile())
                GPlatform::Core::Logger::Write(GPlatform::Core::LogLevel::Error,
                    L"Active theme profile could not be saved during editor shutdown.");
            GPlatform::Editor::CloseAudioEditorWindow();
            GPlatform::Editor::CloseCreatorStudioWindow();
            GPlatform::Editor::CloseLogViewerWindow();
            KillTimer(window, 3);
            KillTimer(window, 4);
            (void)g_androidExportProcess.Cancel();
            if (g_gameRuntime.IsPlaying()) g_gameRuntime.Stop();
            KillTimer(window, 1);
            CancelPendingSceneLoad();
            const bool sceneSaved = !g_scenes.GetCurrentScene() ||
                !g_scenes.GetCurrentScene()->dirty || g_scenes.SaveCurrentScene();
            const bool projectSaved = !g_project.IsOpen() ||
                (g_timeline && !g_timelinePath.empty()
                    ? GPlatform::Project::ProjectDocument::Save(
                        g_project, *g_timeline, g_assets, g_timelinePath)
                    : g_project.Save());
            if (g_timelineWindow) DestroyWindow(g_timelineWindow);
            DestroyTimelineSession();
            g_mainWindow = nullptr;
            g_panels.Shutdown();
            if (g_project.IsOpen() && sceneSaved && projectSaved)
                GPlatform::Project::ProjectRecoveryService::Discard(g_project.GetRootDirectory());
            GPlatform::Core::Logger::Write(GPlatform::Core::LogLevel::Info, L"Editor shutdown requested.");
            PostQuitMessage(0);
            return 0;
        }
        default:
            return DefWindowProcW(window, message, wParam, lParam);
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }

    int RunEditor(HINSTANCE instance, int showCommand)
    {
        auto& startupTheme = GPlatform::Editor::ThemeManager::Instance();
        const auto legacyThemePath = GetThemeConfigPath();
        try
        {
            g_themeRepository = std::make_unique<GPlatform::Editor::ThemeRepository>(
                GetThemeRepositoryPath(), startupTheme);
        }
        catch (...)
        {
            GPlatform::Core::Logger::Write(GPlatform::Core::LogLevel::Error,
                L"Theme profile repository could not be allocated.");
            return static_cast<int>(ERROR_NOT_ENOUGH_MEMORY);
        }
        if (!g_themeRepository->InitializeRepository(legacyThemePath))
        {
            GPlatform::Core::Logger::Write(GPlatform::Core::LogLevel::Error,
                L"Theme profile repository initialization failed; attempting recovery.");
            if (!g_themeRepository->RecoverRepository())
            {
                GPlatform::Core::Logger::Write(GPlatform::Core::LogLevel::Error,
                    L"Theme profile repository recovery failed.");
                g_themeRepository.reset();
                return static_cast<int>(ERROR_INVALID_DATA);
            }
        }
        WNDCLASSEXW windowClass{};
        windowClass.cbSize = sizeof(windowClass);
        windowClass.style = CS_HREDRAW | CS_VREDRAW;
        windowClass.lpfnWndProc = WindowProcedure;
        windowClass.hInstance = instance;
        windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        windowClass.hbrBackground = CreateSolidBrush(GPlatform::Editor::ThemeManager::Instance().Palette().windowBackground);
        windowClass.lpszClassName = WindowClassName;

        if (!windowClass.hbrBackground || RegisterClassExW(&windowClass) == 0)
        {
            if (windowClass.hbrBackground) DeleteObject(windowClass.hbrBackground);
            return static_cast<int>(GetLastError());
        }

        const HWND window = CreateWindowExW(0, WindowClassName, WindowTitle,
            WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1440, 900,
            nullptr, CreateEditorMenu(), instance, nullptr);
        if (!window)
        {
            UnregisterClassW(WindowClassName, instance);
            DeleteObject(windowClass.hbrBackground);
            return static_cast<int>(GetLastError());
        }

        GPlatform::Editor::ThemeManager::Instance().SetRootIdentity(window, "gplatform.main-editor");
        (void)GPlatform::Editor::ThemeManager::Instance().RegisterWidgetTreeLogicalIdentities(window);
        GPlatform::Editor::ThemeManager::Instance().ApplyToWindow(window);
        ShowWindow(window, showCommand);
        UpdateWindow(window);
        MSG message{};
        while (GetMessageW(&message, nullptr, 0, 0) > 0)
        {
            if (message.message == WM_KEYDOWN && (GetKeyState(VK_CONTROL) & 0x8000) != 0)
            {
                wchar_t focusClass[32]{};
                const HWND focus = GetFocus();
                const bool textEditing = focus &&
                    GetClassNameW(focus, focusClass, static_cast<int>(std::size(focusClass))) > 0 &&
                    _wcsicmp(focusClass, L"Edit") == 0;
                if (!textEditing && message.wParam == 'Z')
                {
                    (void)g_panels.Undo(g_scenes.GetCurrentScene());
                    continue;
                }
                if (!textEditing && message.wParam == 'Y')
                {
                    (void)g_panels.Redo(g_scenes.GetCurrentScene());
                    continue;
                }
            }
            // Observe the thread's message queue before dispatch so keyboard and
            // mouse input also works while a child editor control has focus.
            LPARAM inputLParam = message.lParam;
            if (message.message == WM_MOUSEMOVE && message.hwnd && message.hwnd != g_mainWindow)
            {
                POINT cursor{static_cast<short>(LOWORD(message.lParam)),
                             static_cast<short>(HIWORD(message.lParam))};
                MapWindowPoints(message.hwnd, g_mainWindow, &cursor, 1);
                inputLParam = MAKELPARAM(static_cast<short>(cursor.x), static_cast<short>(cursor.y));
            }
            g_input.ProcessWin32Message(message.message, message.wParam, inputLParam);
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        DeleteObject(windowClass.hbrBackground);
        UnregisterClassW(WindowClassName, instance);
        return static_cast<int>(message.wParam);
    }
}

int GPlatform::Editor::RunWindowsEditorHost(HINSTANCE instance, int showCommand)
{

    if (!RegisterApplicationCompositionStages() || !g_application.Initialize())
    {
        MessageBoxW(nullptr, L"GPlatform application services could not be composed or initialized.",
            WindowTitle, MB_OK | MB_ICONERROR);
        g_application.Shutdown();
        return EXIT_FAILURE;
    }

    GPlatform::Core::Logger::Write(GPlatform::Core::LogLevel::Info,
        L"GPlatform startup. Version " GPLATFORM_VERSION);

    int result = EXIT_FAILURE;
    try { result = RunEditor(instance, showCommand); }
    catch (...)
    {
        GPlatform::Core::Logger::Write(GPlatform::Core::LogLevel::Error,
            L"Unhandled exception in editor startup.");
        MessageBoxW(nullptr, L"An unexpected error occurred.", WindowTitle, MB_OK | MB_ICONERROR);
    }

    g_application.Shutdown();
    return result;
}
