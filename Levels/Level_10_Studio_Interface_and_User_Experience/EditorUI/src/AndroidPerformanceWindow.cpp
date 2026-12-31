#include "GPlatform/Editor/AndroidPerformanceWindow.hpp"
#include "GPlatform/Editor/AndroidExportProcessBridge.hpp"
#include "GPlatform/Editor/AndroidShaderCompilerWindow.hpp"

#include <Windows.h>
#include <commdlg.h>
#include <objbase.h>
#include <shlobj.h>
#include <shellapi.h>

#include <algorithm>
#include <array>
#include <filesystem>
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
        constexpr wchar_t WindowClass[] = L"GPlatform.AndroidPerformance.Window";
        constexpr int TimerId = 71;
        enum Control : int
        {
            ProjectEdit = 5101, ProjectBrowse, PackageEdit, ApaEdit, ApaBrowse,
            BuildReportEdit, BuildReportBrowse, DeploymentReportEdit, DeploymentReportBrowse,
            WorkspaceEdit, WorkspaceBrowse, DeviceCombo, RefreshDevicesControlId, InspectDeviceControlId,
            ScenarioEdit, GraphicsCombo, ResolutionEdit, DeployProfileControlId, ApaDoctor,
            BeginApaSession, LaunchApaControlId, SessionEdit, SessionBrowse, TraceEdit, TraceBrowse,
            MetricsEdit, MetricsBrowse, CompleteApaSession, BaselineMetricsEdit,
            BaselineMetricsBrowse, CandidateMetricsEdit, CandidateMetricsBrowse,
            CompareMetricsControlId, VisualBaselineEdit, VisualBaselineBrowse, CaptureBaselineControlId,
            VisualCandidateEdit, VisualCandidateBrowse, CaptureCandidateControlId, CompareVisualControlId,
            OpenOperationLog, CancelOperation, StatusText, OpenAndroidStudio, PrepareStudioProfilerControlId, CompleteStudioProfilerControlId,
            ValidationLockEdit, ValidationLockBrowse, ValidationArchiveEdit, ValidationArchiveBrowse,
            ValidationLicenseEdit, ValidationLicenseBrowse, ValidationSessionEdit, ValidationSessionBrowse,
            BeginValidationSession, EndValidationSession, OpenShaderCompiler
        };

        enum class Operation
        {
            None, Devices, Device, Deploy, Doctor, Begin, Launch, Complete,
            CompareMetricsControlId, CaptureBaselineControlId, CaptureCandidateControlId, CompareVisualControlId,
            ValidationBegin, ValidationEnd, OpenStudio, StudioPrepare, StudioComplete
        };

        struct WindowState
        {
            HWND window = nullptr;
            HWND deviceCombo = nullptr;
            HWND status = nullptr;
            HWND sessionEdit = nullptr;
            std::vector<std::wstring> serials;
            std::filesystem::path root;
            std::filesystem::path python;
            std::filesystem::path logPath;
            AndroidExportProcess process;
            Operation operation = Operation::None;
        };

        std::unique_ptr<WindowState> g_state;

        HWND AddControl(HWND parent, const wchar_t* klass, const wchar_t* text, DWORD style,
            int x, int y, int width, int height, int id = 0)
        {
            return CreateWindowExW(0, klass, text, WS_CHILD | WS_VISIBLE | style,
                x, y, width, height, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                GetModuleHandleW(nullptr), nullptr);
        }

        void AddLabel(HWND parent, const wchar_t* text, int x, int y, int width = 125)
        {
            AddControl(parent, L"STATIC", text, SS_LEFT, x, y + 4, width, 22);
        }

        HWND AddEdit(HWND parent, int id, const wchar_t* initial, int x, int y, int width)
        {
            return AddControl(parent, L"EDIT", initial, WS_TABSTOP | ES_AUTOHSCROLL,
                x, y, width, 25, id);
        }

        void AddButton(HWND parent, int id, const wchar_t* text, int x, int y, int width = 92)
        {
            AddControl(parent, L"BUTTON", text, WS_TABSTOP | BS_PUSHBUTTON,
                x, y, width, 27, id);
        }

        std::wstring ReadText(HWND parent, int id)
        {
            HWND control = GetDlgItem(parent, id);
            const int length = GetWindowTextLengthW(control);
            std::wstring value(static_cast<std::size_t>(std::max(length, 0)) + 1, L'\0');
            if (length > 0) GetWindowTextW(control, value.data(), length + 1);
            value.resize(static_cast<std::size_t>(std::max(length, 0)));
            return value;
        }

        std::filesystem::path ReadPath(HWND parent, int id)
        {
            return std::filesystem::path(ReadText(parent, id));
        }

        void WriteText(HWND parent, int id, const std::wstring& value)
        {
            SetWindowTextW(GetDlgItem(parent, id), value.c_str());
        }

        std::wstring Utf8ToWide(const std::string& value)
        {
            if (value.empty()) return {};
            const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                value.data(), static_cast<int>(value.size()), nullptr, 0);
            if (count <= 0) return L"Operation completed; see the operation log for details.";
            std::wstring result(static_cast<std::size_t>(count), L'\0');
            MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                value.data(), static_cast<int>(value.size()), result.data(), count);
            return result;
        }

        std::filesystem::path PickFolder(HWND owner, const wchar_t* title)
        {
            BROWSEINFOW dialog{};
            dialog.hwndOwner = owner;
            dialog.lpszTitle = title;
            dialog.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
            PIDLIST_ABSOLUTE selected = SHBrowseForFolderW(&dialog);
            if (!selected) return {};
            std::array<wchar_t, 32768> path{};
            const bool valid = SHGetPathFromIDListW(selected, path.data()) != FALSE;
            CoTaskMemFree(selected);
            return valid ? std::filesystem::path(path.data()) : std::filesystem::path{};
        }

        std::filesystem::path PickFile(HWND owner, const wchar_t* filter, const wchar_t* extension,
            bool save = false)
        {
            std::array<wchar_t, 32768> path{};
            OPENFILENAMEW dialog{};
            dialog.lStructSize = sizeof(dialog);
            dialog.hwndOwner = owner;
            dialog.lpstrFilter = filter;
            dialog.lpstrFile = path.data();
            dialog.nMaxFile = static_cast<DWORD>(path.size());
            dialog.lpstrDefExt = extension;
            dialog.Flags = OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
            const BOOL accepted = save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog);
            return accepted ? std::filesystem::path(path.data()) : std::filesystem::path{};
        }

        std::wstring SelectedSerial(const WindowState& state)
        {
            const LRESULT index = SendMessageW(state.deviceCombo, CB_GETCURSEL, 0, 0);
            if (index == CB_ERR || static_cast<std::size_t>(index) >= state.serials.size()) return {};
            return state.serials[static_cast<std::size_t>(index)];
        }

        void SetStatus(WindowState& state, const std::wstring& message)
        {
            SetWindowTextW(state.status, message.c_str());
        }

        std::filesystem::path Script(const WindowState& state, const wchar_t* name)
        {
            const auto source = state.root /
                L"Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python" / name;
            std::error_code error;
            if (std::filesystem::is_regular_file(source, error) && !error) return source;
            return state.root / L"GPlatform/AndroidExporter" / name;
        }

        bool Start(WindowState& state, Operation operation, const std::filesystem::path& script,
            const std::vector<std::wstring>& arguments)
        {
            if (state.process.Poll() == AndroidExportProcessState::Running)
            {
                SetStatus(state, L"Another Android operation is running. Wait for it or cancel it first.");
                return false;
            }
            const auto project = ReadPath(state.window, ProjectEdit);
            const auto workspace = ReadPath(state.window, WorkspaceEdit);
            std::error_code projectError;
            if (project.empty() || !std::filesystem::is_directory(project, projectError) || projectError)
            {
                SetStatus(state, L"Select an existing generated Android Gradle project first.");
                return false;
            }
            if (workspace.empty())
            {
                SetStatus(state, L"Select a writable Android performance workspace first.");
                return false;
            }
            std::error_code error;
            std::filesystem::create_directories(workspace, error);
            if (error || !std::filesystem::is_directory(workspace))
            {
                SetStatus(state, L"The selected performance workspace cannot be created.");
                return false;
            }
            state.logPath = workspace / L"level10-android-performance.log";
            std::wstring launchError;
            if (!state.process.StartScriptCommand(state.python, script, arguments,
                workspace, state.logPath, &launchError))
            {
                SetStatus(state, launchError.empty() ? L"Could not start Android operation." : launchError);
                return false;
            }
            state.operation = operation;
            SetStatus(state, L"Running asynchronously. The editor remains responsive; progress and diagnostics are written to the operation log.");
            SetTimer(state.window, TimerId, 200, nullptr);
            return true;
        }

        std::vector<std::wstring> ProjectArgs(const WindowState& state)
        {
            return { L"--project-dir", ReadText(state.window, ProjectEdit) };
        }

        void BrowsePath(HWND window, int editId, bool folder, const wchar_t* title,
            const wchar_t* filter = L"All files (*.*)\0*.*\0\0", const wchar_t* extension = L"*")
        {
            const auto selected = folder ? PickFolder(window, title) : PickFile(window, filter, extension);
            if (!selected.empty()) WriteText(window, editId, selected.wstring());
        }

        void PopulateDevices(WindowState& state, const std::string& json)
        {
            SendMessageW(state.deviceCombo, CB_RESETCONTENT, 0, 0);
            state.serials.clear();
            const std::regex object(R"rx(\{[^{}]*"serial"\s*:\s*"([^"]+)"[^{}]*"state"\s*:\s*"([^"]+)"[^{}]*\})rx");
            const std::regex model(R"rx("model"\s*:\s*"([^"]*)")rx");
            for (std::sregex_iterator it(json.begin(), json.end(), object), end; it != end; ++it)
            {
                const std::string serial = (*it)[1].str();
                const std::string deviceState = (*it)[2].str();
                const std::string block = it->str();
                std::smatch modelMatch;
                const std::string modelName = std::regex_search(block, modelMatch, model)
                    ? modelMatch[1].str() : std::string("unknown model");
                const std::wstring label = Utf8ToWide(serial + "  [" + deviceState + "]  " + modelName);
                const LRESULT row = SendMessageW(state.deviceCombo, CB_ADDSTRING, 0,
                    reinterpret_cast<LPARAM>(label.c_str()));
                if (row != CB_ERR && row != CB_ERRSPACE)
                {
                    state.serials.push_back(Utf8ToWide(serial));
                    SendMessageW(state.deviceCombo, CB_SETITEMDATA, static_cast<WPARAM>(row),
                        static_cast<LPARAM>(state.serials.size() - 1));
                }
            }
            // Deliberately leave the selection empty: device discovery never authorizes deployment.
        }

        std::string ReadLog(const std::filesystem::path& path)
        {
            std::ifstream input(path, std::ios::binary);
            if (!input) return {};
            std::string value((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
            constexpr std::size_t maxDisplay = 12000;
            if (value.size() > maxDisplay) value.erase(0, value.size() - maxDisplay);
            return value;
        }

        void PollOperation(WindowState& state)
        {
            DWORD exitCode = 1;
            const auto processState = state.process.Poll(&exitCode);
            if (processState == AndroidExportProcessState::Running) return;
            KillTimer(state.window, TimerId);
            const std::string output = ReadLog(state.logPath);
            const bool success = processState == AndroidExportProcessState::Succeeded;
            if (success && state.operation == Operation::Devices)
                PopulateDevices(state, output);
            if (success && (state.operation == Operation::Begin || state.operation == Operation::StudioPrepare))
            {
                const std::regex sessionFile(R"rx("sessionFile"\s*:\s*"([^"]+)")rx");
                std::smatch match;
                if (std::regex_search(output, match, sessionFile))
                {
                    const auto session = ReadPath(state.window, WorkspaceEdit) / Utf8ToWide(match[1].str());
                    WriteText(state.window, SessionEdit, session.wstring());
                }
            }
            std::wstring message = success ? L"Completed successfully." :
                (processState == AndroidExportProcessState::Failed
                    ? L"Failed (exit code " + std::to_wstring(exitCode) + L")."
                    : L"Operation did not start.");
            message += L"\r\n";
            message += Utf8ToWide(output);
            SetStatus(state, message);
            state.operation = Operation::None;
        }

        void PrepareStudioProfiler(WindowState& state)
        {
            const auto serial = SelectedSerial(state);
            const auto package = ReadText(state.window, PackageEdit);
            const auto build = ReadPath(state.window, BuildReportEdit);
            const auto workspace = ReadPath(state.window, WorkspaceEdit);
            const auto scenario = ReadText(state.window, ScenarioEdit);
            if (serial.empty() || package.empty() || build.empty() || workspace.empty() || scenario.empty())
            {
                SetStatus(state, L"Select a device, application ID, verified Profile build report, workspace and scenario ID.");
                return;
            }
            const auto session = workspace / L"android-studio-profiler-session.json";
            auto args = ProjectArgs(state);
            args.insert(args.end(), { L"prepare", L"--serial", serial, L"--package", package,
                L"--build-report", build.wstring(), L"--scenario-id", scenario,
                L"--output", session.wstring() });
            (void)Start(state, Operation::StudioPrepare,
                Script(state, L"gplatform_android_studio_profiler.py"), args);
        }

        void CompleteStudioProfiler(WindowState& state)
        {
            const auto session = ReadPath(state.window, SessionEdit);
            const auto trace = ReadPath(state.window, TraceEdit);
            const auto metrics = ReadPath(state.window, MetricsEdit);
            if (session.empty() || trace.empty())
            {
                SetStatus(state, L"Select the prepared Android Studio Profiler session and exported Perfetto/System Trace file.");
                return;
            }
            auto args = ProjectArgs(state);
            args.insert(args.end(), { L"complete", L"--session", session.wstring(),
                L"--trace", trace.wstring(), L"--output", session.wstring() });
            if (!metrics.empty()) args.insert(args.end(), { L"--metrics", metrics.wstring() });
            (void)Start(state, Operation::StudioComplete,
                Script(state, L"gplatform_android_studio_profiler.py"), args);
        }

        void LaunchAndroidStudio(WindowState& state)
        {
            const auto project = ReadPath(state.window, ProjectEdit);
            if (project.empty())
            {
                SetStatus(state, L"Select an existing generated Android Gradle project first.");
                return;
            }
            if (ReadPath(state.window, WorkspaceEdit).empty())
                WriteText(state.window, WorkspaceEdit,
                    (project / L".gplatform-profiler-workspace").wstring());
            (void)Start(state, Operation::OpenStudio,
                Script(state, L"gplatform_android_exporter.py"),
                { L"--open-existing", project.wstring() });
        }

        void RefreshDevices(WindowState& state)
        {
            auto args = ProjectArgs(state);
            args.push_back(L"devices");
            (void)Start(state, Operation::Devices, Script(state, L"gplatform_android_adb.py"), args);
        }

        void InspectDevice(WindowState& state)
        {
            const auto serial = SelectedSerial(state);
            if (serial.empty()) { SetStatus(state, L"Select an explicit device; no device is auto-selected."); return; }
            auto args = ProjectArgs(state);
            args.insert(args.end(), { L"device", L"--serial", serial });
            (void)Start(state, Operation::Device, Script(state, L"gplatform_android_adb.py"), args);
        }

        void DeployProfile(WindowState& state)
        {
            const auto serial = SelectedSerial(state);
            const auto build = ReadPath(state.window, BuildReportEdit);
            const auto report = ReadPath(state.window, DeploymentReportEdit);
            if (serial.empty() || build.empty() || report.empty())
            { SetStatus(state, L"Select a device, verified Profile build report and deployment report output path."); return; }
            auto args = ProjectArgs(state);
            args.insert(args.end(), { L"deploy-profile", L"--serial", serial, L"--build-report", build.wstring(),
                L"--report", report.wstring(), L"--timeout", L"180" });
            (void)Start(state, Operation::Deploy, Script(state, L"gplatform_android_adb.py"), args);
        }

        void RunApaDoctor(WindowState& state)
        {
            const auto serial = SelectedSerial(state);
            const auto package = ReadText(state.window, PackageEdit);
            const auto apa = ReadPath(state.window, ApaEdit);
            if (serial.empty() || package.empty() || apa.empty())
            { SetStatus(state, L"Select a device, application ID and APA executable before running preflight."); return; }
            auto args = ProjectArgs(state);
            args.insert(args.end(), { L"doctor", L"--serial", serial, L"--package", package, L"--apa", apa.wstring() });
            (void)Start(state, Operation::Doctor, Script(state, L"gplatform_android_apa_provider.py"), args);
        }

        void BeginApa(WindowState& state)
        {
            const auto serial = SelectedSerial(state);
            const auto package = ReadText(state.window, PackageEdit);
            const auto apa = ReadPath(state.window, ApaEdit);
            const auto build = ReadPath(state.window, BuildReportEdit);
            const auto deployment = ReadPath(state.window, DeploymentReportEdit);
            const auto workspace = ReadPath(state.window, WorkspaceEdit);
            const auto scenario = ReadText(state.window, ScenarioEdit);
            const auto resolution = ReadText(state.window, ResolutionEdit);
            const LRESULT apiIndex = SendMessageW(GetDlgItem(state.window, GraphicsCombo), CB_GETCURSEL, 0, 0);
            const std::wstring api = apiIndex == 1 ? L"OpenGLES" : L"Vulkan";
            if (serial.empty() || package.empty() || apa.empty() || build.empty() || deployment.empty()
                || workspace.empty() || scenario.empty() || resolution.empty())
            { SetStatus(state, L"Complete the device, package, APA, build, deployment, workspace and scenario fields."); return; }
            auto args = ProjectArgs(state);
            args.insert(args.end(), { L"begin", L"--serial", serial, L"--package", package,
                L"--apa", apa.wstring(), L"--build-report", build.wstring(),
                L"--deployment-report", deployment.wstring(), L"--output", workspace.wstring(),
                L"--scenario-id", scenario, L"--graphics-api", api, L"--resolution", resolution });
            (void)Start(state, Operation::Begin, Script(state, L"gplatform_android_apa_provider.py"), args);
        }

        void LaunchApa(WindowState& state)
        {
            const auto session = ReadPath(state.window, SessionEdit);
            const auto apa = ReadPath(state.window, ApaEdit);
            if (session.empty() || apa.empty()) { SetStatus(state, L"Select the prepared APA session and APA executable."); return; }
            (void)Start(state, Operation::Launch, Script(state, L"gplatform_android_apa_provider.py"),
                { L"launch", L"--session", session.wstring(), L"--apa", apa.wstring() });
        }

        void CompleteApa(WindowState& state)
        {
            const auto session = ReadPath(state.window, SessionEdit);
            const auto serial = SelectedSerial(state);
            const auto trace = ReadPath(state.window, TraceEdit);
            const auto metrics = ReadPath(state.window, MetricsEdit);
            if (session.empty() || serial.empty() || trace.empty() || metrics.empty())
            { SetStatus(state, L"Select the prepared session, same device, APA Perfetto trace and normalized metrics JSON."); return; }
            auto args = ProjectArgs(state);
            args.insert(args.end(), { L"complete", L"--session", session.wstring(), L"--serial", serial,
                L"--trace", trace.wstring(), L"--metrics", metrics.wstring() });
            (void)Start(state, Operation::Complete, Script(state, L"gplatform_android_apa_provider.py"), args);
        }

        void CompareMetrics(WindowState& state)
        {
            const auto baseline = ReadPath(state.window, BaselineMetricsEdit);
            const auto candidate = ReadPath(state.window, CandidateMetricsEdit);
            if (baseline.empty() || candidate.empty()) { SetStatus(state, L"Select baseline and candidate normalized APA metrics JSON files."); return; }
            const auto report = ReadPath(state.window, WorkspaceEdit) / L"apa-comparison.json";
            (void)Start(state, Operation::CompareMetrics, Script(state, L"gplatform_android_apa_provider.py"),
                { L"compare", L"--baseline", baseline.wstring(), L"--candidate", candidate.wstring(),
                  L"--require-session-provenance", L"--output", report.wstring() });
        }

        void CaptureScreenshot(WindowState& state, bool baseline)
        {
            const auto serial = SelectedSerial(state);
            const auto scenario = ReadText(state.window, ScenarioEdit);
            auto destination = ReadPath(state.window, baseline ? VisualBaselineEdit : VisualCandidateEdit);
            if (baseline && destination.empty())
            {
                destination = PickFile(state.window, L"PNG images (*.png)\0*.png\0All files (*.*)\0*.*\0\0", L"png", true);
                if (!destination.empty()) WriteText(state.window, VisualBaselineEdit, destination.wstring());
            }
            if (serial.empty() || destination.empty() || scenario.empty())
            { SetStatus(state, L"Select one authorized device, a scenario ID and a PNG destination."); return; }
            if (!baseline && !ReadPath(state.window, VisualBaselineEdit).empty()
                && destination.lexically_normal() == ReadPath(state.window, VisualBaselineEdit).lexically_normal())
            { SetStatus(state, L"Baseline and candidate screenshots must use different files."); return; }
            auto args = ProjectArgs(state);
            args.insert(args.end(), { L"screenshot", L"--serial", serial, L"--output", destination.wstring(),
                L"--scenario-id", scenario });
            (void)Start(state, baseline ? Operation::CaptureBaseline : Operation::CaptureCandidate,
                Script(state, L"gplatform_android_adb.py"), args);
        }

        void CompareVisual(WindowState& state)
        {
            const auto baseline = ReadPath(state.window, VisualBaselineEdit);
            const auto candidate = ReadPath(state.window, VisualCandidateEdit);
            const auto workspace = ReadPath(state.window, WorkspaceEdit);
            if (baseline.empty() || candidate.empty() || workspace.empty())
            { SetStatus(state, L"Capture or select both baseline and candidate PNGs, and select a workspace."); return; }
            if (baseline.lexically_normal() == candidate.lexically_normal())
            { SetStatus(state, L"Baseline and candidate screenshots must be different files."); return; }
            const auto report = workspace / L"visual-comparison.json";
            (void)Start(state, Operation::CompareVisual, Script(state, L"compare_android_visual_baseline.py"),
                { L"--baseline", baseline.wstring(), L"--candidate", candidate.wstring(),
                  L"--output", report.wstring(), L"--channel-threshold", L"8",
                  L"--max-changed-percent", L"0.5", L"--require-capture-provenance" });
        }


        void BeginVulkanValidation(WindowState& state)
        {
            const auto serial = SelectedSerial(state);
            const auto package = ReadText(state.window, PackageEdit);
            const auto lock = ReadPath(state.window, ValidationLockEdit);
            const auto archive = ReadPath(state.window, ValidationArchiveEdit);
            const auto license = ReadPath(state.window, ValidationLicenseEdit);
            auto session = ReadPath(state.window, ValidationSessionEdit);
            if (session.empty())
            {
                session = PickFile(state.window, L"JSON files (*.json)\0*.json\0All files (*.*)\0*.*\0\0", L"json", true);
                if (!session.empty()) WriteText(state.window, ValidationSessionEdit, session.wstring());
            }
            if (serial.empty() || package.empty() || lock.empty() || archive.empty() || license.empty() || session.empty())
            {
                SetStatus(state, L"Select one explicit debuggable Android device, application ID, reviewed validation lock, Khronos binary ZIP, LICENSE.txt and an external session JSON path.");
                return;
            }
            auto args = ProjectArgs(state);
            args.insert(args.end(), { L"begin", L"--serial", serial, L"--package", package,
                L"--lock", lock.wstring(), L"--layer-archive", archive.wstring(),
                L"--license-file", license.wstring(), L"--session", session.wstring() });
            (void)Start(state, Operation::ValidationBegin,
                Script(state, L"gplatform_android_vulkan_validation.py"), args);
        }

        void EndVulkanValidation(WindowState& state)
        {
            const auto serial = SelectedSerial(state);
            const auto session = ReadPath(state.window, ValidationSessionEdit);
            if (serial.empty() || session.empty())
            {
                SetStatus(state, L"Select the same physical Android device and its Vulkan validation session JSON.");
                return;
            }
            auto args = ProjectArgs(state);
            args.insert(args.end(), { L"end", L"--serial", serial, L"--session", session.wstring() });
            (void)Start(state, Operation::ValidationEnd,
                Script(state, L"gplatform_android_vulkan_validation.py"), args);
        }

        void CreateControls(WindowState& state)
        {
            HWND window = state.window;
            AddLabel(window, L"Generated Android project", 18, 15, 145);
            AddEdit(window, ProjectEdit, L"", 165, 12, 680);
            AddButton(window, ProjectBrowse, L"Browse...", 855, 11, 100);

            AddLabel(window, L"Application ID", 18, 48, 145);
            AddEdit(window, PackageEdit, L"", 165, 45, 250);
            AddLabel(window, L"APA executable", 430, 48, 110);
            AddEdit(window, ApaEdit, L"", 540, 45, 315);
            AddButton(window, ApaBrowse, L"Browse...", 855, 44, 100);

            AddLabel(window, L"Profile build report", 18, 81, 145);
            AddEdit(window, BuildReportEdit, L"", 165, 78, 680);
            AddButton(window, BuildReportBrowse, L"Browse...", 855, 77, 100);

            AddLabel(window, L"Deployment report", 18, 114, 145);
            AddEdit(window, DeploymentReportEdit, L"", 165, 111, 680);
            AddButton(window, DeploymentReportBrowse, L"Save as...", 855, 110, 100);

            AddLabel(window, L"Session workspace", 18, 147, 145);
            AddEdit(window, WorkspaceEdit, L"", 165, 144, 680);
            AddButton(window, WorkspaceBrowse, L"Browse...", 855, 143, 100);

            AddLabel(window, L"Android device", 18, 180, 145);
            state.deviceCombo = AddControl(window, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
                165, 177, 510, 260, DeviceCombo);
            AddButton(window, RefreshDevicesControlId, L"Refresh", 685, 176, 90);
            AddButton(window, InspectDeviceControlId, L"Inspect", 780, 176, 90);
            AddButton(window, DeployProfileControlId, L"Deploy verified Profile", 875, 176, 125);

            AddLabel(window, L"Scenario ID", 18, 213, 145);
            AddEdit(window, ScenarioEdit, L"main-menu", 165, 210, 250);
            AddLabel(window, L"Graphics API", 430, 213, 100);
            HWND api = AddControl(window, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST,
                530, 210, 150, 180, GraphicsCombo);
            SendMessageW(api, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Vulkan"));
            SendMessageW(api, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"OpenGLES"));
            SendMessageW(api, CB_SETCURSEL, 0, 0);
            AddLabel(window, L"Resolution", 695, 213, 80);
            AddEdit(window, ResolutionEdit, L"1920x1080", 775, 210, 180);

            AddButton(window, OpenAndroidStudio, L"Open in Android Studio", 18, 247, 140);
            AddButton(window, PrepareStudioProfilerControlId, L"Prepare Profiler", 165, 247, 125);
            AddButton(window, CompleteStudioProfilerControlId, L"Import Profiler Trace", 296, 247, 145);
            AddButton(window, ApaDoctor, L"APA Preflight", 447, 247, 115);
            AddButton(window, BeginApaSession, L"Prepare APA Session", 568, 247, 140);
            AddButton(window, LaunchApaControlId, L"Launch APA", 714, 247, 105);
            AddButton(window, CompleteApaSession, L"Complete APA", 825, 247, 125);

            AddLabel(window, L"Profiler / APA session JSON", 18, 283, 145);
            state.sessionEdit = AddEdit(window, SessionEdit, L"", 165, 280, 680);
            AddButton(window, SessionBrowse, L"Browse...", 855, 279, 100);

            AddLabel(window, L"Profiler / Perfetto trace", 18, 316, 145);
            AddEdit(window, TraceEdit, L"", 165, 313, 680);
            AddButton(window, TraceBrowse, L"Browse...", 855, 312, 100);

            AddLabel(window, L"Normalized metrics", 18, 349, 145);
            AddEdit(window, MetricsEdit, L"", 165, 346, 680);
            AddButton(window, MetricsBrowse, L"Browse...", 855, 345, 100);

            AddLabel(window, L"Baseline metrics", 18, 382, 145);
            AddEdit(window, BaselineMetricsEdit, L"", 165, 379, 680);
            AddButton(window, BaselineMetricsBrowse, L"Browse...", 855, 378, 100);
            AddLabel(window, L"Candidate metrics", 18, 415, 145);
            AddEdit(window, CandidateMetricsEdit, L"", 165, 412, 680);
            AddButton(window, CandidateMetricsBrowse, L"Browse...", 855, 411, 100);
            AddButton(window, CompareMetricsControlId, L"Compare performance baseline", 18, 445, 230);

            AddLabel(window, L"Visual baseline PNG", 18, 480, 145);
            AddEdit(window, VisualBaselineEdit, L"", 165, 477, 680);
            AddButton(window, VisualBaselineBrowse, L"Browse...", 855, 476, 100);
            AddButton(window, CaptureBaselineControlId, L"Capture baseline", 18, 510, 150);
            AddLabel(window, L"Candidate PNG", 185, 513, 110);
            AddEdit(window, VisualCandidateEdit, L"", 295, 510, 550);
            AddButton(window, VisualCandidateBrowse, L"Browse...", 855, 509, 100);
            AddButton(window, CaptureCandidateControlId, L"Capture candidate", 18, 543, 150);
            AddButton(window, CompareVisualControlId, L"Compare visual baseline", 185, 543, 190);

            AddLabel(window, L"Vulkan validation lock", 18, 579, 145);
            AddEdit(window, ValidationLockEdit, L"", 165, 576, 680);
            AddButton(window, ValidationLockBrowse, L"Browse...", 855, 575, 100);
            AddLabel(window, L"Khronos Android binary ZIP", 18, 612, 145);
            AddEdit(window, ValidationArchiveEdit, L"", 165, 609, 680);
            AddButton(window, ValidationArchiveBrowse, L"Browse...", 855, 608, 100);
            AddLabel(window, L"Khronos LICENSE.txt", 18, 645, 145);
            AddEdit(window, ValidationLicenseEdit, L"", 165, 642, 680);
            AddButton(window, ValidationLicenseBrowse, L"Browse...", 855, 641, 100);
            AddLabel(window, L"Validation session", 18, 678, 145);
            AddEdit(window, ValidationSessionEdit, L"", 165, 675, 550);
            AddButton(window, ValidationSessionBrowse, L"Save as...", 720, 674, 100);
            AddButton(window, BeginValidationSession, L"Begin layer session", 825, 674, 105);
            AddButton(window, EndValidationSession, L"Restore / End", 935, 674, 85);

            AddLabel(window, L"Operation status / JSON result", 18, 714, 230);
            state.status = AddControl(window, L"EDIT", L"Layer provisioning is not proof of runtime activation. Query the Level 5 validation status after the renderer creates its Vulkan instance.",
                WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL,
                18, 740, 940, 140, StatusText);
            AddButton(window, OpenOperationLog, L"Open operation log", 18, 887, 150);
            AddButton(window, CancelOperation, L"Cancel operation", 178, 887, 140);
            AddButton(window, OpenShaderCompiler, L"Shader Compiler...", 330, 887, 160);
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
                if (wParam == TimerId) { PollOperation(*state); return 0; }
                break;
            case WM_COMMAND:
                if (HIWORD(wParam) != BN_CLICKED) break;
                switch (LOWORD(wParam))
                {
                case ProjectBrowse: BrowsePath(window, ProjectEdit, true, L"Select generated Android Gradle project"); return 0;
                case ApaBrowse:
                    BrowsePath(window, ApaEdit, false, L"Select Android Performance Analyzer executable",
                        L"Applications (*.exe;*.app;*)\0*.exe;*.app;*\0All files (*.*)\0*.*\0\0", L"exe"); return 0;
                case BuildReportBrowse:
                    BrowsePath(window, BuildReportEdit, false, L"Select verified Profile build report",
                        L"JSON files (*.json)\0*.json\0All files (*.*)\0*.*\0\0", L"json"); return 0;
                case DeploymentReportBrowse:
                {
                    const auto path = PickFile(window, L"JSON files (*.json)\0*.json\0All files (*.*)\0*.*\0\0", L"json", true);
                    if (!path.empty()) WriteText(window, DeploymentReportEdit, path.wstring());
                    return 0;
                }
                case WorkspaceBrowse: BrowsePath(window, WorkspaceEdit, true, L"Select APA session and capture workspace"); return 0;
                case OpenAndroidStudio: LaunchAndroidStudio(*state); return 0;
                case PrepareStudioProfilerControlId: PrepareStudioProfilerControlId(*state); return 0;
                case CompleteStudioProfilerControlId: CompleteStudioProfilerControlId(*state); return 0;
                case RefreshDevicesControlId: RefreshDevicesControlId(*state); return 0;
                case InspectDeviceControlId: InspectDeviceControlId(*state); return 0;
                case DeployProfileControlId: DeployProfileControlId(*state); return 0;
                case ApaDoctor: RunApaDoctor(*state); return 0;
                case BeginApaSession: BeginApa(*state); return 0;
                case LaunchApaControlId: LaunchApaControlId(*state); return 0;
                case SessionBrowse:
                    BrowsePath(window, SessionEdit, false, L"Select Android Studio Profiler or APA session JSON", L"JSON files (*.json)\0*.json\0All files (*.*)\0*.*\0\0", L"json"); return 0;
                case TraceBrowse:
                    BrowsePath(window, TraceEdit, false, L"Select Android Studio Profiler or Perfetto trace", L"Perfetto traces (*.pftrace;*.perfetto-trace;*.trace)\0*.pftrace;*.perfetto-trace;*.trace\0All files (*.*)\0*.*\0\0", L"pftrace"); return 0;
                case MetricsBrowse:
                    BrowsePath(window, MetricsEdit, false, L"Select optional Profiler / APA metrics JSON", L"JSON files (*.json)\0*.json\0All files (*.*)\0*.*\0\0", L"json"); return 0;
                case CompleteApaSession: CompleteApa(*state); return 0;
                case BaselineMetricsBrowse:
                    BrowsePath(window, BaselineMetricsEdit, false, L"Select baseline APA metrics", L"JSON files (*.json)\0*.json\0All files (*.*)\0*.*\0\0", L"json"); return 0;
                case CandidateMetricsBrowse:
                    BrowsePath(window, CandidateMetricsEdit, false, L"Select candidate APA metrics", L"JSON files (*.json)\0*.json\0All files (*.*)\0*.*\0\0", L"json"); return 0;
                case CompareMetricsControlId: CompareMetricsControlId(*state); return 0;
                case VisualBaselineBrowse:
                    BrowsePath(window, VisualBaselineEdit, false, L"Select approved visual baseline PNG",
                        L"PNG images (*.png)\0*.png\0All files (*.*)\0*.*\0\0", L"png"); return 0;
                case CaptureBaselineControlId: CaptureScreenshot(*state, true); return 0;
                case VisualCandidateBrowse:
                {
                    const auto path = PickFile(window, L"PNG images (*.png)\0*.png\0All files (*.*)\0*.*\0\0", L"png", true);
                    if (!path.empty()) WriteText(window, VisualCandidateEdit, path.wstring());
                    return 0;
                }
                case CaptureCandidateControlId: CaptureScreenshot(*state, false); return 0;
                case CompareVisualControlId: CompareVisualControlId(*state); return 0;
                case ValidationLockBrowse:
                    BrowsePath(window, ValidationLockEdit, false, L"Select reviewed Vulkan validation lock JSON",
                        L"JSON files (*.json)\0*.json\0All files (*.*)\0*.*\0\0", L"json"); return 0;
                case ValidationArchiveBrowse:
                    BrowsePath(window, ValidationArchiveEdit, false, L"Select pinned Khronos Android validation binary ZIP",
                        L"ZIP archives (*.zip)\0*.zip\0All files (*.*)\0*.*\0\0", L"zip"); return 0;
                case ValidationLicenseBrowse:
                    BrowsePath(window, ValidationLicenseEdit, false, L"Select Khronos LICENSE.txt",
                        L"Text files (*.txt)\0*.txt\0All files (*.*)\0*.*\0\0", L"txt"); return 0;
                case ValidationSessionBrowse:
                {
                    const auto path = PickFile(window, L"JSON files (*.json)\0*.json\0All files (*.*)\0*.*\0\0", L"json", true);
                    if (!path.empty()) WriteText(window, ValidationSessionEdit, path.wstring());
                    return 0;
                }
                case BeginValidationSession: BeginVulkanValidation(*state); return 0;
                case EndValidationSession: EndVulkanValidation(*state); return 0;
                case OpenShaderCompiler: ShowAndroidShaderCompilerWindow(window, state->root, state->python); return 0;
                case OpenOperationLog:
                {
                    std::error_code logError;
                    if (!state->logPath.empty() && std::filesystem::is_regular_file(state->logPath, logError) && !logError)
                        (void)ShellExecuteW(window, L"open", state->logPath.c_str(), nullptr,
                            state->logPath.parent_path().c_str(), SW_SHOWNORMAL);
                    else SetStatus(*state, L"No operation log exists yet.");
                    return 0;
                }
                case CancelOperation:
                {
                    std::wstring error;
                    if (!state->process.Cancel(&error))
                    {
                        SetStatus(*state, error.empty() ? L"Cancellation failed; the operation remains active." : error);
                        return 0;
                    }
                    KillTimer(window, TimerId);
                    state->operation = Operation::None;
                    SetStatus(*state, L"Operation was cancelled. The partial log is available for inspection.");
                    return 0;
                }
                }
                break;
            case WM_CLOSE:
                if (state->process.Poll() == AndroidExportProcessState::Running)
                {
                    const int answer = MessageBoxW(window,
                        L"An Android operation is running. Cancel it and close this window?",
                        L"GPlatform Android Performance", MB_YESNO | MB_ICONWARNING);
                    if (answer != IDYES) return 0;
                    std::wstring cancelError;
                    if (!state->process.Cancel(&cancelError))
                    {
                        MessageBoxW(window, cancelError.empty() ? L"Could not cancel the active Android operation." : cancelError.c_str(),
                            L"GPlatform Android Performance", MB_OK | MB_ICONERROR);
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

    void ShowAndroidPerformanceWindow(HWND owner, const std::filesystem::path& gplatformRoot,
        const std::filesystem::path& pythonExecutable)
    {
        if (g_state && g_state->window && IsWindow(g_state->window))
        {
            ShowWindow(g_state->window, SW_SHOW);
            SetForegroundWindow(g_state->window);
            return;
        }
        std::error_code pythonError;
        if (gplatformRoot.empty() || pythonExecutable.empty()
            || !std::filesystem::is_regular_file(pythonExecutable, pythonError) || pythonError)
        {
            MessageBoxW(owner, L"GPlatform source root or Python 3 executable could not be discovered.",
                L"GPlatform Android Performance", MB_OK | MB_ICONERROR);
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
            MessageBoxW(owner, L"Could not register Android performance window class.",
                L"GPlatform Android Performance", MB_OK | MB_ICONERROR);
            return;
        }
        g_state = std::make_unique<WindowState>();
        g_state->root = gplatformRoot;
        g_state->python = pythonExecutable;
        HWND window = CreateWindowExW(WS_EX_APPWINDOW, WindowClass,
            L"GPlatform Studio - Android Devices & Performance Analysis",
            WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1040, 1000,
            owner, nullptr, GetModuleHandleW(nullptr), g_state.get());
        if (!window)
        {
            g_state.reset();
            MessageBoxW(owner, L"Could not create Android performance window.",
                L"GPlatform Android Performance", MB_OK | MB_ICONERROR);
            return;
        }
        ShowWindow(window, SW_SHOW);
        UpdateWindow(window);
    }
}
