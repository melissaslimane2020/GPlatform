#include "GPlatform/Project/ProjectManifest.hpp"
#include <Windows.h>
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <utility>
#include <string>

namespace
{
    std::string ToUtf8(const std::wstring& value)
    {
        if (value.empty()) return {};
        const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
        if (size <= 0) throw std::runtime_error("Invalid project manifest Unicode string");
        std::string result(static_cast<std::size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), size, nullptr, nullptr);
        return result;
    }

    std::wstring FromUtf8(const std::string& value)
    {
        if (value.empty()) return {};
        const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0);
        if (size <= 0) throw std::runtime_error("Invalid UTF-8 in project manifest");
        std::wstring result(static_cast<std::size_t>(size), L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), size);
        return result;
    }
}

namespace GPlatform::Project
{
    bool ProjectManifest::Save(const std::filesystem::path& path) const
    {
        try
        {
            const auto temporary = path.wstring() + L".tmp";
            {
                std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
                if (!file) return false;
                file << "GPLATFORM_PROJECT " << CurrentVersion << '\n';
                file << "id " << std::quoted(id) << '\n';
                file << "name " << std::quoted(ToUtf8(name)) << '\n';
                file << "start_scene " << std::quoted(ToUtf8(startScene)) << '\n';
                file << "asset_directory " << std::quoted(ToUtf8(assetDirectory)) << '\n';
                file << "start_timeline " << std::quoted(ToUtf8(startTimeline)) << '\n';
                file.flush();
                if (!file) return false;
            }
            // Validate the complete temporary document before replacing the last
            // known-good manifest. Never delete the destination as a rename fallback.
            ProjectManifest verified;
            if (!Load(temporary, verified) || verified.id != id || verified.name != name)
            {
                std::error_code cleanup;
                std::filesystem::remove(temporary, cleanup);
                return false;
            }

            const auto backup = path.wstring() + L".bak";
            const DWORD attributes = GetFileAttributesW(path.c_str());
            if (attributes != INVALID_FILE_ATTRIBUTES)
            {
                if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
                    !CopyFileW(path.c_str(), backup.c_str(), FALSE))
                {
                    std::error_code cleanup;
                    std::filesystem::remove(temporary, cleanup);
                    return false;
                }
            }
            else if (GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND)
            {
                std::error_code cleanup;
                std::filesystem::remove(temporary, cleanup);
                return false;
            }

            if (!MoveFileExW(temporary.c_str(), path.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            {
                std::error_code cleanup;
                std::filesystem::remove(temporary, cleanup);
                return false;
            }
            return true;
        }
        catch (...) { return false; }
    }

    bool ProjectManifest::Load(const std::filesystem::path& path, ProjectManifest& output)
    {
        try
        {
            std::ifstream file(path, std::ios::binary);
            std::string signature;
            unsigned version = 0;
            if (!(file >> signature >> version) || signature != "GPLATFORM_PROJECT" ||
                (version != 1 && version != CurrentVersion))
                return false;

            ProjectManifest candidate;
            candidate.version = CurrentVersion;
            std::string key, value;
            while (file >> key)
            {
                if (!(file >> std::quoted(value))) return false;
                if (key == "id") candidate.id = value;
                else if (key == "name") candidate.name = FromUtf8(value);
                else if (key == "start_scene") candidate.startScene = FromUtf8(value);
                else if (key == "asset_directory") candidate.assetDirectory = FromUtf8(value);
                else if (key == "start_timeline") candidate.startTimeline = FromUtf8(value);
            }
            if (candidate.id.empty() || candidate.name.empty() || candidate.assetDirectory.empty() ||
                candidate.startTimeline.empty())
                return false;
            output = std::move(candidate);
            return true;
        }
        catch (...) { return false; }
    }
}
