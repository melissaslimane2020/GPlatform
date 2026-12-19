#include "GPlatform/Configuration/PlatformPaths.hpp"

#include <system_error>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#elif defined(__ANDROID__)
#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>
#else
#error "Configuration PlatformPaths supports Windows and Android only"
#endif

namespace GPlatform::Configuration::Platform {
namespace {
bool ValidIdentity(std::string_view value) noexcept {
    if (value.empty() || value == "." || value == "..") return false;
    for (const unsigned char c : value) {
        const bool alpha = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        const bool digit = c >= '0' && c <= '9';
        if (!alpha && !digit && c != '_' && c != '-') return false;
    }
    return true;
}
}

ConfigurationResult<void> PreparePrivateDirectory(const std::filesystem::path& directory) {
    if (directory.empty() || !directory.is_absolute())
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::InvalidArgument, "Configuration directory must be an absolute path");

    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error)
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Io, "Cannot create configuration directory: " + error.message());

    // Reject links/reparse points in every existing component before applying
    // final-directory permissions. FileStore repeats handle-level checks when
    // opening the actual snapshot to close the remaining TOCTOU window.
    std::filesystem::path current = directory.root_path();
    for (const auto& component : directory.relative_path()) {
        current /= component;
        const auto status = std::filesystem::symlink_status(current, error);
        if (error || std::filesystem::is_symlink(status))
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Security, "Configuration path contains a symbolic link or cannot be inspected");
#if defined(_WIN32)
        const auto attributes = ::GetFileAttributesW(current.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Security, "Configuration path contains a Windows reparse point");
#endif
    }
    if (!std::filesystem::is_directory(directory, error) || error)
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Security, "Configuration storage path is not a directory");

#if defined(_WIN32)
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!::ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:P(A;;FA;;;OW)", SDDL_REVISION_1, &descriptor, nullptr))
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Security, "Cannot create owner-only configuration directory ACL");
    BOOL present = FALSE, defaulted = FALSE;
    PACL acl = nullptr;
    const bool extracted = ::GetSecurityDescriptorDacl(descriptor, &present, &acl, &defaulted) != FALSE;
    const DWORD applied = extracted && present
        ? ::SetNamedSecurityInfoW(const_cast<LPWSTR>(directory.c_str()), SE_FILE_OBJECT,
            DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
            nullptr, nullptr, acl, nullptr)
        : ERROR_INVALID_ACL;
    ::LocalFree(descriptor);
    if (applied != ERROR_SUCCESS)
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Security, "Cannot apply owner-only configuration directory ACL");
#else
    struct stat info{};
    if (::lstat(directory.c_str(), &info) != 0 || !S_ISDIR(info.st_mode) ||
        info.st_uid != ::geteuid() || ::chmod(directory.c_str(), S_IRWXU) != 0 ||
        ::lstat(directory.c_str(), &info) != 0 || (info.st_mode & 0777) != 0700)
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Security, "Configuration directory must be owned by the current user with mode 0700");
#endif
    return {};
}

ConfigurationResult<std::filesystem::path> ResolveUserConfigurationDirectory(
    const std::filesystem::path& androidPrivateFilesRoot) {
    std::filesystem::path directory;
#if defined(_WIN32)
    const auto knownFolder = UserConfigurationDirectory();
    if (knownFolder.empty())
        return ConfigurationResult<std::filesystem::path>::Failure(
            ConfigurationErrorCode::Io, "Windows user configuration folder could not be resolved");
    directory = std::filesystem::path(knownFolder) / L"Configuration";
#elif defined(__ANDROID__)
    if (androidPrivateFilesRoot.empty() || !androidPrivateFilesRoot.is_absolute())
        return ConfigurationResult<std::filesystem::path>::Failure(
            ConfigurationErrorCode::InvalidArgument,
            "Android requires the application's private Context.getFilesDir() path");
    directory = androidPrivateFilesRoot / "GPlatform" / "Configuration";
#endif
    auto prepared = PreparePrivateDirectory(directory);
    if (!prepared) return prepared.Error();
    return directory;
}

ConfigurationResult<std::filesystem::path> ResolveProjectConfigurationDirectory(
    const std::filesystem::path& configurationRoot, std::string_view projectId) {
    if (!ValidIdentity(projectId))
        return ConfigurationResult<std::filesystem::path>::Failure(
            ConfigurationErrorCode::InvalidArgument, "Project identity is empty or contains unsafe path characters");
    if (configurationRoot.empty() || !configurationRoot.is_absolute())
        return ConfigurationResult<std::filesystem::path>::Failure(
            ConfigurationErrorCode::InvalidArgument, "Project configuration root must be absolute");
    const auto directory = configurationRoot / "Projects" / std::string(projectId) / "Configuration";
    auto prepared = PreparePrivateDirectory(directory);
    if (!prepared) return prepared.Error();
    return directory;
}

}
