#include "GPlatform/Configuration/PlatformPaths.hpp"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <vector>
#elif defined(__ANDROID__)
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#else
#error "Configuration PlatformPaths supports Windows and Android only"
#endif

namespace GPlatform::Configuration::Platform {
namespace {
#if defined(_WIN32)
bool SetCurrentUserAsOwner(const std::filesystem::path& path) {
    HANDLE token = nullptr;
    if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    DWORD required = 0;
    (void)::GetTokenInformation(token, TokenUser, nullptr, 0, &required);
    if (required == 0) { ::CloseHandle(token); return false; }
    std::vector<unsigned char> buffer(required);
    const bool read = ::GetTokenInformation(token, TokenUser, buffer.data(), required, &required) != FALSE;
    ::CloseHandle(token);
    if (!read) return false;
    auto* user = reinterpret_cast<TOKEN_USER*>(buffer.data());
    PSID existingOwner = nullptr;
    PSECURITY_DESCRIPTOR existingDescriptor = nullptr;
    const DWORD inspected = ::GetNamedSecurityInfoW(const_cast<LPWSTR>(path.c_str()),
        SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &existingOwner, nullptr, nullptr, nullptr,
        &existingDescriptor);
    const bool alreadyOwned = inspected == ERROR_SUCCESS && existingOwner &&
        ::EqualSid(existingOwner, user->User.Sid);
    if (existingDescriptor) ::LocalFree(existingDescriptor);
    if (alreadyOwned) return true;
    return ::SetNamedSecurityInfoW(const_cast<LPWSTR>(path.c_str()), SE_FILE_OBJECT,
        OWNER_SECURITY_INFORMATION, user->User.Sid, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}
#endif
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
#if defined(__ANDROID__)
    // Walk from the filesystem root using directory descriptors. O_NOFOLLOW
    // is applied to every component and mkdirat is anchored to the already
    // verified parent, so a symlink cannot redirect directory creation.
    int parent = ::open(directory.root_path().c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (parent < 0)
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Security, "Cannot open the configuration filesystem root safely");
    for (const auto& componentPath : directory.relative_path()) {
        const auto component = componentPath.string();
        if (component.empty() || component == "." || component == ".." ||
            component.find('/') != std::string::npos) {
            ::close(parent);
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Security, "Configuration path contains an unsafe component");
        }
        int child = ::openat(parent, component.c_str(),
            O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        if (child < 0 && errno == ENOENT) {
            if (::mkdirat(parent, component.c_str(), 0700) != 0 && errno != EEXIST) {
                ::close(parent);
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::Io, "Cannot create a configuration directory component");
            }
            child = ::openat(parent, component.c_str(),
                O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        }
        if (child < 0) {
            ::close(parent);
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Security,
                "Configuration path contains a link, non-directory, or inaccessible component");
        }
        struct stat componentInfo{};
        if (::fstat(child, &componentInfo) != 0 || !S_ISDIR(componentInfo.st_mode)) {
            ::close(child);
            ::close(parent);
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Security, "Configuration path component is not a directory");
        }
        ::close(parent);
        parent = child;
    }
    struct stat finalInfo{};
    if (::fstat(parent, &finalInfo) != 0 || !S_ISDIR(finalInfo.st_mode) ||
        finalInfo.st_uid != ::geteuid() || ::fchmod(parent, S_IRWXU) != 0 ||
        ::fstat(parent, &finalInfo) != 0 || (finalInfo.st_mode & 0777) != 0700) {
        ::close(parent);
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Security,
            "Configuration directory must be owned by the current user with mode 0700");
    }
    ::close(parent);
    return {};
#else
    // Windows has no supported std::filesystem equivalent of openat. Create
    // one component at a time and inspect each component through a handle
    // opened with FILE_FLAG_OPEN_REPARSE_POINT before proceeding.
    std::filesystem::path current = directory.root_path();
    for (const auto& component : directory.relative_path()) {
        if (component == L"." || component == L"..")
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Security, "Configuration path contains an unsafe component");
        current /= component;
        DWORD attributes = ::GetFileAttributesW(current.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            const DWORD failure = ::GetLastError();
            if (failure != ERROR_FILE_NOT_FOUND && failure != ERROR_PATH_NOT_FOUND)
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::Io, "Cannot inspect a configuration path component");
            const BOOL created = ::CreateDirectoryW(current.c_str(), nullptr);
            const DWORD createError = created ? ERROR_SUCCESS : ::GetLastError();
            if (!created && createError != ERROR_ALREADY_EXISTS)
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::Io, "Cannot create a configuration directory component");
            if (created && !SetCurrentUserAsOwner(current))
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::Security, "Cannot assign the current user as configuration directory owner");
        }
        HANDLE handle = ::CreateFileW(current.c_str(), FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Security, "Cannot safely open a configuration path component");
        FILE_ATTRIBUTE_TAG_INFO tag{};
        const BOOL inspected = ::GetFileInformationByHandleEx(
            handle, FileAttributeTagInfo, &tag, sizeof(tag));
        ::CloseHandle(handle);
        if (!inspected || (tag.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
            (tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Security, "Configuration path contains a reparse point or non-directory");
    }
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
