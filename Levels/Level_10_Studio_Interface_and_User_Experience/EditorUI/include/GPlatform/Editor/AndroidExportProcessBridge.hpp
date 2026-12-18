#pragma once

#include <Windows.h>
#include <filesystem>
#include <string>

namespace GPlatform::Editor
{
    struct AndroidExportRequest final
    {
        std::filesystem::path gplatformRoot;
        std::filesystem::path pythonExecutable;
        std::filesystem::path projectExportManifest;
        std::filesystem::path androidProfile;
        std::filesystem::path workspaceRoot;
        std::filesystem::path extractedProjectRoot;
        std::filesystem::path generatedProject;
    };

    enum class AndroidExportProcessState : unsigned char
    {
        NotStarted,
        Running,
        Succeeded,
        Failed
    };

    // Owns one asynchronous Level 2 exporter child process. The editor polls
    // State() from its UI thread and never waits synchronously during a build.
    class AndroidExportProcess final
    {
    public:
        AndroidExportProcess() = default;
        ~AndroidExportProcess();
        AndroidExportProcess(const AndroidExportProcess&) = delete;
        AndroidExportProcess& operator=(const AndroidExportProcess&) = delete;

        [[nodiscard]] bool StartManifestComposition(const AndroidExportRequest& request,
            std::wstring* error = nullptr) noexcept;
        [[nodiscard]] bool StartProjectGeneration(const AndroidExportRequest& request,
            std::wstring* error = nullptr) noexcept;
        // Call only from an explicit Open in Android Studio user action.
        [[nodiscard]] bool StartOpenExistingProject(const AndroidExportRequest& request,
            std::wstring* error = nullptr) noexcept;

        [[nodiscard]] AndroidExportProcessState Poll(DWORD* exitCode = nullptr,
            std::wstring* error = nullptr) noexcept;
        [[nodiscard]] bool Cancel(std::wstring* error = nullptr) noexcept;
        void Close() noexcept;
        [[nodiscard]] DWORD ProcessId() const noexcept { return m_processId; }
        [[nodiscard]] const std::filesystem::path& LogPath() const noexcept { return m_logPath; }

        [[nodiscard]] static std::wstring QuoteWindowsArgument(const std::wstring& value);

    private:
        [[nodiscard]] bool Start(const std::filesystem::path& executable,
            const std::filesystem::path& workingDirectory,
            const std::wstring& arguments, const std::filesystem::path& logPath,
            std::wstring* error) noexcept;

        HANDLE m_process = nullptr;
        DWORD m_processId = 0;
        std::filesystem::path m_logPath;
    };
}
