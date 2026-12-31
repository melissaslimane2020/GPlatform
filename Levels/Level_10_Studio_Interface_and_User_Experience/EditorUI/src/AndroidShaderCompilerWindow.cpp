#include "GPlatform/Editor/AndroidShaderCompilerWindow.hpp"
#include "GPlatform/Editor/AndroidExportProcessBridge.hpp"

#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>

#include <algorithm>
#include <filesystem>
#include <exception>
#include <fstream>
#include <iterator>
#include <memory>
#include <regex>
#include <string>
#include <system_error>
#include <vector>

namespace GPlatform::Editor
{
namespace
{
    constexpr wchar_t WindowClass[] = L"GPlatform.AndroidShaderCompiler.Window";
    constexpr UINT_PTR TimerId = 83;
    enum Control : int
    {
        BackendCombo = 6201, ManifestEdit, ManifestBrowse, OutputEdit, OutputBrowse,
        CacheEdit, CacheBrowse, NdkEdit, NdkBrowse, LockEdit, LockBrowse,
        BuildShaders, OpenLog, CancelBuild, StatusEdit, LogEdit
    };

    struct WindowState
    {
        HWND window{};
        HWND backend{};
        HWND status{};
        HWND log{};
        std::filesystem::path root;
        std::filesystem::path python;
        std::filesystem::path logPath;
        std::filesystem::path reportPath;
        AndroidExportProcess process;
        bool running{false};
    };
    std::unique_ptr<WindowState> g_state;

    HWND AddControl(HWND parent, const wchar_t* klass, const wchar_t* text, DWORD style,
                    int x, int y, int width, int height, int id = 0)
    {
        return CreateWindowExW(0, klass, text, WS_CHILD | WS_VISIBLE | style,
            x, y, width, height, parent,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
            GetModuleHandleW(nullptr), nullptr);
    }
    void AddLabel(HWND parent, const wchar_t* text, int x, int y, int width = 140)
    {
        AddControl(parent, L"STATIC", text, SS_LEFT, x, y + 4, width, 22);
    }
    HWND AddEdit(HWND parent, int id, const wchar_t* value, int x, int y, int width)
    {
        return AddControl(parent, L"EDIT", value, WS_TABSTOP | ES_AUTOHSCROLL, x, y, width, 25, id);
    }
    void AddButton(HWND parent, int id, const wchar_t* text, int x, int y, int width = 100)
    {
        AddControl(parent, L"BUTTON", text, WS_TABSTOP | BS_PUSHBUTTON, x, y, width, 27, id);
    }
    std::wstring ReadText(HWND parent, int id)
    {
        const auto control = GetDlgItem(parent, id);
        const int length = GetWindowTextLengthW(control);
        std::wstring value(static_cast<std::size_t>(std::max(length, 0)) + 1, L'\0');
        if (length > 0) GetWindowTextW(control, value.data(), length + 1);
        value.resize(static_cast<std::size_t>(std::max(length, 0)));
        return value;
    }
    std::filesystem::path ReadPath(HWND parent, int id) { return std::filesystem::path(ReadText(parent, id)); }
    void WriteText(HWND parent, int id, const std::filesystem::path& value)
    {
        SetWindowTextW(GetDlgItem(parent, id), value.c_str());
    }
    void SetStatus(WindowState& state, const std::wstring& value)
    {
        SetWindowTextW(state.status, value.c_str());
    }
    std::filesystem::path PickFile(HWND owner, const wchar_t* filter, const wchar_t* extension)
    {
        wchar_t path[32768]{};
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = owner;
        dialog.lpstrFilter = filter;
        dialog.lpstrFile = path;
        dialog.nMaxFile = static_cast<DWORD>(std::size(path));
        dialog.lpstrDefExt = extension;
        dialog.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST;
        return GetOpenFileNameW(&dialog) ? std::filesystem::path(path) : std::filesystem::path{};
    }
    std::filesystem::path PickFolder(HWND owner)
    {
        BROWSEINFOW dialog{};
        dialog.hwndOwner = owner;
        dialog.lpszTitle = L"Select shader output or cache directory";
        dialog.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
        PIDLIST_ABSOLUTE selected = SHBrowseForFolderW(&dialog);
        if (!selected) return {};
        wchar_t path[MAX_PATH]{};
        const bool valid = SHGetPathFromIDListW(selected, path) != FALSE;
        CoTaskMemFree(selected);
        return valid ? std::filesystem::path(path) : std::filesystem::path{};
    }
    std::filesystem::path ScriptPath(const WindowState& state, const wchar_t* scriptName)
    {
        const auto source = state.root /
            L"Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python" /
            scriptName;
        std::error_code error;
        if (std::filesystem::is_regular_file(source, error) && !error) return source;
        return state.root / L"GPlatform/AndroidExporter" / scriptName;
    }
    std::string ReadFile(const std::filesystem::path& path, std::size_t limit)
    {
        std::error_code error;
        const auto size = std::filesystem::file_size(path, error);
        if (error || size > limit) return {};
        std::ifstream input(path, std::ios::binary);
        if (!input) return {};
        return std::string((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    }
    std::string ReadTail(const std::filesystem::path& path, std::size_t limit)
    {
        std::ifstream input(path, std::ios::binary);
        if (!input) return {};
        input.seekg(0, std::ios::end);
        const auto end = static_cast<std::streamoff>(input.tellg());
        if (end <= 0) return {};
        const auto count = std::min<std::streamoff>(end, static_cast<std::streamoff>(limit));
        input.seekg(end - count, std::ios::beg);
        std::string value(static_cast<std::size_t>(count), '\0');
        input.read(value.data(), static_cast<std::streamsize>(count));
        value.resize(static_cast<std::size_t>(input.gcount()));
        return value;
    }
    std::wstring ToWide(const std::string& value)
    {
        if (value.empty()) return {};
        const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
            value.data(), static_cast<int>(value.size()), nullptr, 0);
        if (count <= 0) return L"";
        std::wstring result(static_cast<std::size_t>(count), L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
            value.data(), static_cast<int>(value.size()), result.data(), count);
        return result;
    }
    std::string JsonString(const std::string& json, const char* key)
    {
        const std::regex expression(std::string("\"") + key + R"rx("\s*:\s*"([^"]*)")rx");
        std::smatch match;
        return std::regex_search(json, match, expression) ? match[1].str() : std::string{};
    }
    bool JsonTrue(const std::string& json, const char* key)
    {
        const std::regex expression(std::string("\"") + key + R"rx("\s*:\s*true\b)rx");
        return std::regex_search(json, expression);
    }
    double JsonNumber(const std::string& json, const char* key)
    {
        const std::regex expression(std::string("\"") + key + R"rx("\s*:\s*([0-9]+(?:\.[0-9]+)?))rx");
        std::smatch match;
        if (!std::regex_search(json, match, expression)) return 0.0;
        try { return std::stod(match[1].str()); }
        catch (...) { return 0.0; }
    }
    double SumNumbers(const std::string& json, const char* key)
    {
        const std::regex expression(std::string("\"") + key + R"rx("\s*:\s*([0-9]+(?:\.[0-9]+)?))rx");
        double total = 0.0;
        for (auto it = std::sregex_iterator(json.begin(), json.end(), expression);
             it != std::sregex_iterator(); ++it)
        {
            try { total += std::stod((*it)[1].str()); }
            catch (...) { return 0.0; }
        }
        return total;
    }
    std::size_t CountTrue(const std::string& json, const char* key)
    {
        const std::regex expression(std::string("\"") + key + R"rx("\s*:\s*true\b)rx");
        return static_cast<std::size_t>(std::distance(
            std::sregex_iterator(json.begin(), json.end(), expression),
            std::sregex_iterator()));
    }
    std::size_t ArtifactCount(const std::string& json)
    {
        const auto key = json.find("\"artifacts\"");
        if (key == std::string::npos) return 0;
        const auto begin = json.find('[', key);
        if (begin == std::string::npos) return 0;
        std::size_t count = 0;
        int objectDepth = 0;
        bool inString = false;
        bool escaped = false;
        for (std::size_t i = begin + 1; i < json.size(); ++i)
        {
            const char c = json[i];
            if (inString)
            {
                if (escaped) escaped = false;
                else if (c == '\\') escaped = true;
                else if (c == '"') inString = false;
                continue;
            }
            if (c == '"') { inString = true; continue; }
            if (c == '{')
            {
                if (objectDepth == 0) ++count;
                ++objectDepth;
            }
            else if (c == '}')
            {
                if (objectDepth > 0) --objectDepth;
            }
            else if (c == ']' && objectDepth == 0) break;
        }
        return count;
    }
    void RefreshLog(WindowState& state)
    {
        const auto log = ReadTail(state.logPath, 16000);
        SetWindowTextW(state.log, ToWide(log).c_str());
    }
    void Poll(WindowState& state)
    {
        DWORD exitCode = STILL_ACTIVE;
        std::wstring error;
        const auto processState = state.process.Poll(&exitCode, &error);
        if (processState == AndroidExportProcessState::Running) return;
        KillTimer(state.window, TimerId);
        state.running = false;
        RefreshLog(state);
        if (processState != AndroidExportProcessState::Succeeded || exitCode != 0)
        {
            SetStatus(state, error.empty()
                ? L"Shader build failed. Inspect the operation log; no successful artifact report was accepted."
                : error);
            return;
        }
        const auto report = ReadFile(state.reportPath, 4 * 1024 * 1024);
        if (report.empty())
        {
            SetStatus(state, L"The process exited successfully but did not produce a readable shader report. Treat this as failure.");
            return;
        }
        const auto schema = JsonString(report, "schema");
        const auto status = JsonString(report, "status");
        const auto target = JsonString(report, "targetEnvironment");
        const auto validation = JsonString(report, "validationLevel");
        const auto compilerVersion = JsonString(report, "compilerVersion");
        const auto shaderAbiVersion = JsonString(report, "engineShaderAbiVersion");
        const auto count = ArtifactCount(report);
        const auto cacheHits = CountTrue(report, "cacheHit");
        const auto durationMs = JsonNumber(report, "totalDurationMs");
        const auto compileMs = SumNumbers(report, "compileDurationMs");
        const auto validationMs = SumNumbers(report, "validationDurationMs");
        const auto reflectionMs = SumNumbers(report, "reflectionDurationMs");
        const auto optimizationMs = SumNumbers(report, "optimizationDurationMs");
        const auto preparationMs = SumNumbers(report, "preparationDurationMs");
        if (schema == "gplatform.android-shader-artifacts.v1" && status == "validated" &&
            target.rfind("vulkan", 0) == 0 && !compilerVersion.empty() &&
            !shaderAbiVersion.empty() && count > 0)
        {
            SetStatus(state, ToWide("Vulkan host compilation, SPIR-V validation, reflection and Level 5 ABI contract checks passed. Compiler: " +
                compilerVersion + "; artifacts: " + std::to_string(count) + "; cache hits: " +
                std::to_string(cacheHits) + "; total: " + std::to_string(durationMs) +
                " ms; compile/validate/reflect/optimize: " + std::to_string(compileMs) + "/" +
                std::to_string(validationMs) + "/" + std::to_string(reflectionMs) + "/" +
                std::to_string(optimizationMs) + " ms; target: " + target +
                ". Device shader-module/pipeline and physical-GPU acceptance are still separate."));
        }
        else if (schema == "gplatform.android-gles-shader-artifacts.v1" &&
                 status == "source-prepared" && target == "opengles3.0" &&
                 validation == "source-policy-only" && !compilerVersion.empty() &&
                 JsonTrue(report, "runtimeCompilationRequired") && count > 0)
        {
            SetStatus(state, ToWide("GLSL ES source prepared by cooker " + compilerVersion +
                ". Artifacts: " + std::to_string(count) + "; cache hits: " +
                std::to_string(cacheHits) + "; preparation: " + std::to_string(preparationMs) + " ms; total: " +
                std::to_string(durationMs) + " ms; target: " + target +
                ". This is not driver compile/link success; runtime compilation on a GLES device is still required."));
        }
        else
        {
            SetStatus(state, L"The report does not satisfy the selected backend's success contract. Treat this build as failed.");
        }
    }
    void StartBuild(WindowState& state)
    {
        try
        {
        if (state.running)
        {
            SetStatus(state, L"A shader build is already running.");
            return;
        }
        const auto manifest = ReadPath(state.window, ManifestEdit);
        const auto output = ReadPath(state.window, OutputEdit);
        const auto cache = ReadPath(state.window, CacheEdit);
        const auto ndk = ReadPath(state.window, NdkEdit);
        const auto lock = ReadPath(state.window, LockEdit);
        std::error_code error;
        if (manifest.empty() || !std::filesystem::is_regular_file(manifest, error) || error)
        {
            SetStatus(state, L"Select an existing shader build manifest.");
            return;
        }
        if (output.empty())
        {
            SetStatus(state, L"Select an output directory for shader artifacts and the report.");
            return;
        }
        const auto outputAbsolute = std::filesystem::absolute(output).lexically_normal();
        const auto manifestAbsolute = std::filesystem::absolute(manifest).lexically_normal();
        std::filesystem::create_directories(outputAbsolute, error);
        if (error || !std::filesystem::is_directory(outputAbsolute, error) || error)
        {
            SetStatus(state, L"The shader output directory could not be created.");
            return;
        }
        std::filesystem::path cacheAbsolute;
        if (!cache.empty())
        {
            cacheAbsolute = std::filesystem::absolute(cache).lexically_normal();
            std::filesystem::create_directories(cacheAbsolute, error);
            if (error || !std::filesystem::is_directory(cacheAbsolute, error) || error)
            {
                SetStatus(state, L"The shader cache directory could not be created.");
                return;
            }
        }
        const bool vulkan = SendMessageW(state.backend, CB_GETCURSEL, 0, 0) == 0;
        const wchar_t* scriptName = vulkan
            ? L"gplatform_android_shader_pipeline.py"
            : L"gplatform_android_gles_shader_pipeline.py";
        const auto script = ScriptPath(state, scriptName);
        if (!std::filesystem::is_regular_file(script, error) || error)
        {
            SetStatus(state, L"The selected Level 2 shader pipeline script is missing.");
            return;
        }
        std::vector<std::wstring> arguments{manifestAbsolute.wstring(), L"--output-dir", outputAbsolute.wstring()};
        if (!cacheAbsolute.empty()) arguments.insert(arguments.end(), { L"--cache-dir", cacheAbsolute.wstring() });
        state.reportPath = outputAbsolute / L"shader-artifacts.json";
        arguments.insert(arguments.end(), { L"--output-manifest", state.reportPath.wstring() });
        if (vulkan && !ndk.empty()) arguments.insert(arguments.end(), { L"--ndk-root", std::filesystem::absolute(ndk).lexically_normal().wstring() });
        if (vulkan && !lock.empty()) arguments.insert(arguments.end(), { L"--lock", std::filesystem::absolute(lock).lexically_normal().wstring() });
        state.logPath = outputAbsolute / L"shader-compiler.log";
        std::filesystem::remove(state.reportPath, error);
        if (error)
        {
            SetStatus(state, L"The previous shader report could not be removed; refusing to accept stale output.");
            return;
        }
        std::wstring launchError;
        if (!state.process.StartScriptCommand(state.python, script, arguments, outputAbsolute,
                                                state.logPath, &launchError))
        {
            SetStatus(state, launchError.empty() ? L"Could not start the shader build process." : launchError);
            return;
        }
        state.running = true;
        SetStatus(state, vulkan
            ? L"Running Vulkan AOT compile, validation and reflection. Runtime GPU pipeline acceptance is not implied."
            : L"Preparing OpenGL ES 3.0 source artifacts. Driver compile/link is not performed by this host step.");
        SetWindowTextW(state.log, L"Shader build started. Diagnostics will appear here.");
        if (!SetTimer(state.window, TimerId, 200, nullptr))
        {
            std::wstring cancelError;
            if (state.process.Cancel(&cancelError))
            {
                state.running = false;
                SetStatus(state, L"Could not schedule shader process monitoring; the operation was cancelled.");
            }
            else
            {
                state.running = true;
                SetStatus(state, cancelError.empty()
                    ? L"Process monitoring could not start and cancellation failed. Use Cancel build or close this window to retry cancellation."
                    : cancelError);
            }
        }
        }
        catch (const std::exception& error)
        {
            SetStatus(state, ToWide(std::string("Shader build setup failed: ") + error.what()));
        }
        catch (...)
        {
            SetStatus(state, L"Shader build setup failed with an unknown filesystem or process error.");
        }
    }
    void CreateControls(WindowState& state)
    {
        const HWND window = state.window;
        AddLabel(window, L"Backend", 18, 20, 120);
        state.backend = AddControl(window, L"COMBOBOX", L"",
            WS_TABSTOP | CBS_DROPDOWNLIST, 150, 17, 230, 160, BackendCombo);
        SendMessageW(state.backend, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Vulkan / SPIR-V"));
        SendMessageW(state.backend, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"OpenGL ES 3.0 / GLSL ES"));
        SendMessageW(state.backend, CB_SETCURSEL, 0, 0);

        AddLabel(window, L"Shader build manifest", 18, 58, 130);
        AddEdit(window, ManifestEdit, L"", 150, 55, 680);
        AddButton(window, ManifestBrowse, L"Browse...", 840, 54, 100);
        AddLabel(window, L"Output directory", 18, 93, 130);
        AddEdit(window, OutputEdit, L"", 150, 90, 680);
        AddButton(window, OutputBrowse, L"Browse...", 840, 89, 100);
        AddLabel(window, L"Content cache (optional)", 18, 128, 130);
        AddEdit(window, CacheEdit, L"", 150, 125, 680);
        AddButton(window, CacheBrowse, L"Browse...", 840, 124, 100);
        AddLabel(window, L"NDK root (Vulkan only)", 18, 163, 130);
        AddEdit(window, NdkEdit, L"", 150, 160, 680);
        AddButton(window, NdkBrowse, L"Browse...", 840, 159, 100);
        AddLabel(window, L"Toolchain lock (optional)", 18, 198, 130);
        AddEdit(window, LockEdit, L"", 150, 195, 680);
        AddButton(window, LockBrowse, L"Browse...", 840, 194, 100);
        AddButton(window, BuildShaders, L"Build / Prepare Shaders", 18, 235, 180);
        AddLabel(window, L"Stage status", 18, 274, 120);
        state.status = AddControl(window, L"EDIT", L"Select a backend and manifest. The UI reports host preparation separately from runtime readiness.",
            ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL, 150, 270, 790, 52, StatusEdit);
        AddLabel(window, L"Compiler output / diagnostics", 18, 337, 180);
        state.log = AddControl(window, L"EDIT", L"", ES_MULTILINE | ES_AUTOVSCROLL |
            ES_READONLY | WS_VSCROLL | ES_WANTRETURN, 18, 362, 922, 220, LogEdit);
        AddButton(window, OpenLog, L"Open operation log", 18, 596, 150);
        AddButton(window, CancelBuild, L"Cancel build", 180, 596, 120);
    }
    LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        auto* state = reinterpret_cast<WindowState*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE)
        {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
            state = static_cast<WindowState*>(create->lpCreateParams);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
            state->window = window;
        }
        if (!state) return DefWindowProcW(window, message, wParam, lParam);
        switch (message)
        {
        case WM_CREATE:
            CreateControls(*state);
            return 0;
        case WM_TIMER:
            if (wParam == TimerId) { Poll(*state); return 0; }
            break;
        case WM_COMMAND:
            if (HIWORD(wParam) != BN_CLICKED) break;
            switch (LOWORD(wParam))
            {
            case ManifestBrowse:
            {
                const auto path = PickFile(window, L"JSON files (*.json)\0*.json\0All files (*.*)\0*.*\0\0", L"json");
                if (!path.empty()) WriteText(window, ManifestEdit, path);
                return 0;
            }
            case OutputBrowse:
            case CacheBrowse:
            {
                const auto path = PickFolder(window);
                if (!path.empty()) WriteText(window, LOWORD(wParam) == OutputBrowse ? OutputEdit : CacheEdit, path);
                return 0;
            }
            case NdkBrowse:
            {
                const auto path = PickFolder(window);
                if (!path.empty()) WriteText(window, NdkEdit, path);
                return 0;
            }
            case LockBrowse:
            {
                const auto path = PickFile(window, L"JSON files (*.json)\0*.json\0All files (*.*)\0*.*\0\0", L"json");
                if (!path.empty()) WriteText(window, LockEdit, path);
                return 0;
            }
            case BuildShaders:
                StartBuild(*state);
                return 0;
            case OpenLog:
                if (!state->logPath.empty())
                    (void)ShellExecuteW(window, L"open", state->logPath.c_str(), nullptr,
                        state->logPath.parent_path().c_str(), SW_SHOWNORMAL);
                else SetStatus(*state, L"No shader operation log exists yet.");
                return 0;
            case CancelBuild:
            {
                if (!state->running) { SetStatus(*state, L"No shader build is running."); return 0; }
                std::wstring error;
                if (!state->process.Cancel(&error))
                {
                    SetStatus(*state, error.empty() ? L"Could not cancel the active shader build." : error);
                    return 0;
                }
                KillTimer(window, TimerId);
                state->running = false;
                SetStatus(*state, L"Shader build cancelled. Inspect the partial log; no successful report is assumed.");
                RefreshLog(*state);
                return 0;
            }
            }
            break;
        case WM_CLOSE:
            if (state->running)
            {
                if (MessageBoxW(window, L"A shader build is running. Cancel it and close this window?",
                    L"GPlatform Android Shader Compiler", MB_YESNO | MB_ICONWARNING) != IDYES) return 0;
                std::wstring error;
                if (!state->process.Cancel(&error))
                {
                    MessageBoxW(window, error.empty() ? L"Could not cancel the shader build." : error.c_str(),
                        L"GPlatform Android Shader Compiler", MB_OK | MB_ICONERROR);
                    return 0;
                }
                KillTimer(window, TimerId);
            }
            DestroyWindow(window);
            return 0;
        case WM_DESTROY:
            state->window = nullptr;
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            if (g_state.get() == state) g_state.reset();
            return 0;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

void ShowAndroidShaderCompilerWindow(HWND owner, const std::filesystem::path& gplatformRoot,
                                     const std::filesystem::path& pythonExecutable)
{
    if (g_state && g_state->window && IsWindow(g_state->window))
    {
        ShowWindow(g_state->window, SW_SHOW);
        SetForegroundWindow(g_state->window);
        return;
    }
    std::error_code error;
    if (gplatformRoot.empty() || pythonExecutable.empty() ||
        !std::filesystem::is_regular_file(pythonExecutable, error) || error)
    {
        MessageBoxW(owner, L"GPlatform source root or Python 3 executable could not be discovered.",
            L"GPlatform Android Shader Compiler", MB_OK | MB_ICONERROR);
        return;
    }
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WindowProcedure;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    windowClass.lpszClassName = WindowClass;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    {
        MessageBoxW(owner, L"Could not register the Android shader compiler window class.",
            L"GPlatform Android Shader Compiler", MB_OK | MB_ICONERROR);
        return;
    }
    g_state = std::make_unique<WindowState>();
    try
    {
        g_state->root = std::filesystem::absolute(gplatformRoot).lexically_normal();
        g_state->python = std::filesystem::absolute(pythonExecutable).lexically_normal();
    }
    catch (...)
    {
        g_state.reset();
        MessageBoxW(owner, L"Could not normalize the GPlatform or Python path.",
            L"GPlatform Android Shader Compiler", MB_OK | MB_ICONERROR);
        return;
    }
    const HWND window = CreateWindowExW(WS_EX_APPWINDOW, WindowClass,
        L"GPlatform Studio - Android Shader Compiler",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 980, 700,
        owner, nullptr, GetModuleHandleW(nullptr), g_state.get());
    if (!window)
    {
        g_state.reset();
        MessageBoxW(owner, L"Could not create the Android shader compiler window.",
            L"GPlatform Android Shader Compiler", MB_OK | MB_ICONERROR);
        return;
    }
    ShowWindow(window, SW_SHOW);
    UpdateWindow(window);
}
}
