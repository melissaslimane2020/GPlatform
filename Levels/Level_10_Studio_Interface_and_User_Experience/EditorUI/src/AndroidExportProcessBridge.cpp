#include "GPlatform/Editor/AndroidExportProcessBridge.hpp"

#include <exception>
#include <vector>

namespace GPlatform::Editor
{
    namespace
    {
        constexpr wchar_t ComposerRelativePath[] =
            L"Levels\\Level_2_Project_Asset_Content_Management\\AssetCooking\\Platforms\\Android\\Exporter\\python\\compose_android_export_manifest.py";
        constexpr wchar_t GeneratorRelativePath[] =
            L"Levels\\Level_2_Project_Asset_Content_Management\\AssetCooking\\Platforms\\Android\\Exporter\\python\\gplatform_android_exporter.py";

        std::filesystem::path ResolveExporterScript(const std::filesystem::path& root,
            const wchar_t* relativePath, const wchar_t* fallbackName)
        {
            const auto canonical = root / relativePath;
            std::error_code error;
            if (std::filesystem::is_regular_file(canonical, error) && !error) return canonical;
            return root / L"GPlatform/AndroidExporter" / fallbackName;
        }

        bool IsFile(const std::filesystem::path& path)
        {
            std::error_code error;
            return !path.empty() && std::filesystem::is_regular_file(path, error) && !error;
        }

        bool IsDirectory(const std::filesystem::path& path)
        {
            std::error_code error;
            return !path.empty() && std::filesystem::is_directory(path, error) && !error;
        }

        void SetError(std::wstring* output, const wchar_t* message)
        {
            if (output) *output = message;
        }

        std::wstring Win32Error(const wchar_t* operation, DWORD code = GetLastError())
        {
            return std::wstring(operation) + L" failed (Win32 error " + std::to_wstring(code) + L")";
        }
    }

    AndroidExportProcess::~AndroidExportProcess()
    {
        if (m_process)
        {
            TerminateProcess(m_process, ERROR_CANCELLED);
            WaitForSingleObject(m_process, 5000);
            CloseHandle(m_process);
            m_process = nullptr;
        }
    }

    std::wstring AndroidExportProcess::QuoteWindowsArgument(const std::wstring& value)
    {
        if (value.empty()) return L"\"\"";
        if (value.find_first_of(L" \t\n\v\"") == std::wstring::npos) return value;

        std::wstring result;
        result.reserve(value.size() + 2);
        result.push_back(L'"');
        std::size_t backslashes = 0;
        for (const wchar_t character : value)
        {
            if (character == L'\\')
            {
                ++backslashes;
                continue;
            }
            if (character == L'"')
            {
                result.append(backslashes * 2 + 1, L'\\');
                result.push_back(L'"');
                backslashes = 0;
                continue;
            }
            result.append(backslashes, L'\\');
            backslashes = 0;
            result.push_back(character);
        }
        result.append(backslashes * 2, L'\\');
        result.push_back(L'"');
        return result;
    }

    bool AndroidExportProcess::Start(const std::filesystem::path& executable,
        const std::filesystem::path& workingDirectory, const std::wstring& arguments,
        const std::filesystem::path& logPath, std::wstring* error)
    {
        if (m_process)
        {
            SetError(error, L"An Android export process is already active.");
            return false;
        }
        if (!IsFile(executable) || !IsDirectory(workingDirectory))
        {
            SetError(error, L"Python executable or Android export working directory is missing.");
            return false;
        }

        try
        {
            m_logPath = logPath;
            std::wstring commandLine = QuoteWindowsArgument(executable.wstring());
            if (!arguments.empty()) commandLine += L" " + arguments;
            std::vector<wchar_t> mutableCommand(commandLine.begin(), commandLine.end());
            mutableCommand.push_back(L'\0');
            SIZE_T attributeBytes = 0;
            InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeBytes);
            std::vector<BYTE> attributeStorage(attributeBytes);
            auto* attributes = reinterpret_cast<PPROC_THREAD_ATTRIBUTE_LIST>(attributeStorage.data());

            SECURITY_ATTRIBUTES security{};
            security.nLength = sizeof(security);
            security.bInheritHandle = TRUE;
            HANDLE logFile = CreateFileW(logPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
                &security, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (logFile == INVALID_HANDLE_VALUE)
            {
                if (error) *error = Win32Error(L"CreateFileW(export log)");
                return false;
            }
            HANDLE nullInput = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (nullInput == INVALID_HANDLE_VALUE)
            {
                const DWORD code = GetLastError();
                CloseHandle(logFile);
                if (error) *error = Win32Error(L"CreateFileW(NUL)", code);
                return false;
            }
            if (!InitializeProcThreadAttributeList(attributes, 1, 0, &attributeBytes))
            {
                const DWORD code = GetLastError();
                CloseHandle(nullInput); CloseHandle(logFile);
                if (error) *error = Win32Error(L"InitializeProcThreadAttributeList", code);
                return false;
            }
            HANDLE inheritedHandles[] = { nullInput, logFile };
            if (!UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                inheritedHandles, sizeof(inheritedHandles), nullptr, nullptr))
            {
                const DWORD code = GetLastError();
                DeleteProcThreadAttributeList(attributes);
                CloseHandle(nullInput); CloseHandle(logFile);
                if (error) *error = Win32Error(L"UpdateProcThreadAttribute", code);
                return false;
            }
            STARTUPINFOEXW startup{};
            startup.StartupInfo.cb = sizeof(startup);
            startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
            startup.StartupInfo.hStdInput = nullInput;
            startup.StartupInfo.hStdOutput = logFile;
            startup.StartupInfo.hStdError = logFile;
            startup.lpAttributeList = attributes;
            PROCESS_INFORMATION process{};
            const BOOL started = CreateProcessW(executable.c_str(), mutableCommand.data(),
                nullptr, nullptr, TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                workingDirectory.c_str(), &startup.StartupInfo, &process);
            const DWORD launchError = started ? ERROR_SUCCESS : GetLastError();
            DeleteProcThreadAttributeList(attributes);
            CloseHandle(nullInput);
            CloseHandle(logFile);
            if (!started)
            {
                if (error) *error = Win32Error(L"CreateProcessW", launchError);
                return false;
            }
            CloseHandle(process.hThread);
            m_process = process.hProcess;
            m_processId = process.dwProcessId;
            return true;
        }
        catch (const std::exception&)
        {
            SetError(error, L"Could not construct the Android export process command.");
            return false;
        }
        catch (...)
        {
            SetError(error, L"Unknown Android export process launch failure.");
            return false;
        }
    }

    bool AndroidExportProcess::StartScriptCommand(const std::filesystem::path& pythonExecutable,
        const std::filesystem::path& script, const std::vector<std::wstring>& arguments,
        const std::filesystem::path& workingDirectory, const std::filesystem::path& logPath,
        std::wstring* error)
    {
        if (!IsFile(script))
        {
            SetError(error, L"The requested Level 2 Android CLI script does not exist.");
            return false;
        }
        if (!IsDirectory(workingDirectory))
        {
            SetError(error, L"The Android CLI working directory does not exist.");
            return false;
        }
        std::wstring commandArguments = QuoteWindowsArgument(script.wstring());
        for (const auto& argument : arguments)
        {
            commandArguments.push_back(L' ');
            commandArguments += QuoteWindowsArgument(argument);
        }
        return Start(pythonExecutable, workingDirectory, commandArguments, logPath, error);
    }

    bool AndroidExportProcess::StartManifestComposition(const AndroidExportRequest& request,
        std::wstring* error)
    {
        const auto script = ResolveExporterScript(request.gplatformRoot, ComposerRelativePath, L"compose_android_export_manifest.py");
        if (!IsFile(script) || !IsFile(request.projectExportManifest) || !IsFile(request.androidProfile) ||
            !IsDirectory(request.extractedProjectRoot) || !IsDirectory(request.workspaceRoot) ||
            request.androidProfile.parent_path().lexically_normal() != request.workspaceRoot.lexically_normal())
        {
            SetError(error, L"Project export manifest, Android profile, extracted project or workspace is missing; profile and workspace must share a directory.");
            return false;
        }
        const auto outputManifest = request.workspaceRoot / L"android-export.json";
        const std::wstring args =
            QuoteWindowsArgument(script.wstring()) + L" " +
            QuoteWindowsArgument(request.projectExportManifest.wstring()) + L" " +
            QuoteWindowsArgument(request.androidProfile.wstring()) +
            L" --asset-root " + QuoteWindowsArgument(request.extractedProjectRoot.wstring()) +
            L" --output " + QuoteWindowsArgument(outputManifest.wstring());
        return Start(request.pythonExecutable, request.workspaceRoot, args,
            request.workspaceRoot / L"android-export-compose.log", error);
    }

    bool AndroidExportProcess::StartProjectGeneration(const AndroidExportRequest& request,
        std::wstring* error)
    {
        const auto script = ResolveExporterScript(request.gplatformRoot, GeneratorRelativePath, L"gplatform_android_exporter.py");
        const auto manifest = request.workspaceRoot / L"android-export.json";
        if (!IsFile(script) || !IsFile(manifest) || !IsDirectory(request.workspaceRoot) || request.generatedProject.empty())
        {
            SetError(error, L"Composed Android manifest, workspace or generated project path is missing.");
            return false;
        }
        std::error_code filesystemError;
        if (std::filesystem::exists(request.generatedProject, filesystemError) &&
            (!std::filesystem::is_directory(request.generatedProject, filesystemError) ||
                !std::filesystem::is_empty(request.generatedProject, filesystemError)))
        {
            SetError(error, L"Generated project path already exists and is not empty.");
            return false;
        }
        const std::wstring args = QuoteWindowsArgument(script.wstring()) + L" " +
            QuoteWindowsArgument(manifest.wstring()) + L" --output " +
            QuoteWindowsArgument(request.generatedProject.wstring());
        return Start(request.pythonExecutable, request.workspaceRoot, args,
            request.workspaceRoot / L"android-export-generate.log", error);
    }

    bool AndroidExportProcess::StartOpenExistingProject(const AndroidExportRequest& request,
        std::wstring* error)
    {
        const auto script = request.gplatformRoot / GeneratorRelativePath;
        if (!IsFile(script) || !IsDirectory(request.generatedProject) || !IsDirectory(request.workspaceRoot))
        {
            SetError(error, L"The generated Android project directory does not exist.");
            return false;
        }
        const std::wstring args = QuoteWindowsArgument(script.wstring()) +
            L" --open-existing " + QuoteWindowsArgument(request.generatedProject.wstring());
        return Start(request.pythonExecutable, request.workspaceRoot, args,
            request.workspaceRoot / L"android-studio-open.log", error);
    }

    AndroidExportProcessState AndroidExportProcess::Poll(DWORD* exitCode,
        std::wstring* error)
    {
        if (!m_process) return AndroidExportProcessState::NotStarted;
        const DWORD wait = WaitForSingleObject(m_process, 0);
        if (wait == WAIT_TIMEOUT) return AndroidExportProcessState::Running;
        if (wait != WAIT_OBJECT_0)
        {
            if (error) *error = Win32Error(L"WaitForSingleObject");
            return AndroidExportProcessState::Failed;
        }
        DWORD code = 1;
        if (!GetExitCodeProcess(m_process, &code))
        {
            if (error) *error = Win32Error(L"GetExitCodeProcess");
            Close();
            return AndroidExportProcessState::Failed;
        }
        if (exitCode) *exitCode = code;
        Close();
        return code == 0 ? AndroidExportProcessState::Succeeded : AndroidExportProcessState::Failed;
    }

    bool AndroidExportProcess::Cancel(std::wstring* error)
    {
        if (!m_process) return true;
        if (!TerminateProcess(m_process, ERROR_CANCELLED))
        {
            const DWORD terminateError = GetLastError();
            const DWORD wait = WaitForSingleObject(m_process, 0);
            if (wait != WAIT_OBJECT_0)
            {
                if (error) *error = Win32Error(L"TerminateProcess", terminateError);
                return false;
            }
        }
        WaitForSingleObject(m_process, 5000);
        Close();
        return true;
    }

    void AndroidExportProcess::Close()
    {
        if (m_process) CloseHandle(m_process);
        m_process = nullptr;
        m_processId = 0;
    }
}
