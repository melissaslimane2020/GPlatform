#include "GPlatform/Configuration/ConfigurationStore.hpp"
#include "GPlatform/Configuration/ConfigurationSerializer.hpp"
#include "GPlatform/Configuration/ConfigurationDeserializer.hpp"
#include "GPlatform/Configuration/ConfigurationIntegrity.hpp"
#include "GPlatform/Configuration/ConfigurationAuthenticator.hpp"
#include "GPlatform/Configuration/PlatformPaths.hpp"
#include "GPlatform/Configuration/ConfigurationSecretProtector.hpp"
#include "GPlatform/Configuration/ConfigurationSecretValue.hpp"
#include "AuthenticatedStoreCapability.hpp"

#include <atomic>
#include <algorithm>
#include <charconv>
#include <functional>
#include <mutex>
#include <system_error>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string_view>
#include <thread>
#include <cerrno>
#include <utility>
#include <variant>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace GPlatform::Configuration {
namespace {
#if defined(_WIN32)
bool BuildCurrentUserOwnerOnlyDescriptor(PSECURITY_DESCRIPTOR& descriptor,
                                         std::vector<unsigned char>& tokenBuffer) {
    HANDLE token = nullptr;
    if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    DWORD required = 0;
    (void)::GetTokenInformation(token, TokenUser, nullptr, 0, &required);
    if (required == 0) { ::CloseHandle(token); return false; }
    tokenBuffer.resize(required);
    const bool tokenRead = ::GetTokenInformation(
        token, TokenUser, tokenBuffer.data(), required, &required) != FALSE;
    ::CloseHandle(token);
    if (!tokenRead) return false;

    PSECURITY_DESCRIPTOR daclDescriptor = nullptr;
    if (!::ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:P(A;;FA;;;OW)", SDDL_REVISION_1, &daclDescriptor, nullptr)) return false;
    BOOL present = FALSE, defaulted = FALSE;
    PACL dacl = nullptr;
    const bool gotDacl = ::GetSecurityDescriptorDacl(
        daclDescriptor, &present, &dacl, &defaulted) != FALSE && present && dacl;
    SECURITY_DESCRIPTOR absoluteDescriptor{};
    auto* user = reinterpret_cast<TOKEN_USER*>(tokenBuffer.data());
    const bool initialized = gotDacl &&
        ::InitializeSecurityDescriptor(&absoluteDescriptor, SECURITY_DESCRIPTOR_REVISION) &&
        ::SetSecurityDescriptorOwner(&absoluteDescriptor, user->User.Sid, FALSE) &&
        ::SetSecurityDescriptorDacl(&absoluteDescriptor, TRUE, dacl, FALSE);
    DWORD descriptorBytes = 0;
    if (initialized)
        (void)::MakeSelfRelativeSD(&absoluteDescriptor, nullptr, &descriptorBytes);
    if (!initialized || descriptorBytes == 0) {
        ::LocalFree(daclDescriptor);
        return false;
    }
    descriptor = static_cast<PSECURITY_DESCRIPTOR>(::LocalAlloc(LPTR, descriptorBytes));
    const bool converted = descriptor &&
        ::MakeSelfRelativeSD(&absoluteDescriptor, descriptor, &descriptorBytes);
    ::LocalFree(daclDescriptor);
    if (!converted) {
        if (descriptor) ::LocalFree(descriptor);
        descriptor = nullptr;
        return false;
    }
    return true;
}
#endif
constexpr std::uintmax_t kMaximumConfigurationFileBytes = 16u * 1024u * 1024u;
constexpr std::string_view kSnapshotHeaderV1 = "GPCS1\n";
constexpr std::string_view kSnapshotHeader = "GPCS2\n";
constexpr std::string_view kSnapshotHeaderV3 = "GPCS3\n";
std::atomic<std::uint64_t> gTemporarySequence{0};
std::mutex gFileSaveMutex;

std::string UniqueSiblingPath(const std::string& target, std::string_view role) {
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto sequence = gTemporarySequence.fetch_add(1, std::memory_order_relaxed);
    const auto thread = std::hash<std::thread::id>{}(std::this_thread::get_id());
#if defined(_WIN32)
    const auto process = static_cast<std::uint64_t>(::GetCurrentProcessId());
#else
    const auto process = static_cast<std::uint64_t>(::getpid());
#endif
    return target + "." + std::string(role) + "." + std::to_string(process) + "." +
           std::to_string(tick) + "." + std::to_string(thread) + "." + std::to_string(sequence);
}




#if defined(_WIN32)
bool ApplyOwnerOnlyAcl(const std::filesystem::path& path, SE_OBJECT_TYPE objectType,
                       std::string& error) {
    PSECURITY_DESCRIPTOR existingDescriptor = nullptr;
    PSID owner = nullptr;
    const DWORD readResult = ::GetNamedSecurityInfoW(
        const_cast<LPWSTR>(path.c_str()), objectType,
        OWNER_SECURITY_INFORMATION, &owner, nullptr, nullptr, nullptr, &existingDescriptor);
    if (readResult != ERROR_SUCCESS || !owner) {
        if (existingDescriptor) ::LocalFree(existingDescriptor);
        error = "Cannot inspect configuration path owner; Win32 error " + std::to_string(readResult);
        return false;
    }
    HANDLE token = nullptr;
    if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token)) {
        ::LocalFree(existingDescriptor);
        error = "Cannot inspect current Windows user";
        return false;
    }
    DWORD needed = 0;
    ::GetTokenInformation(token, TokenUser, nullptr, 0, &needed);
    std::vector<unsigned char> tokenBuffer(needed);
    const bool tokenRead = needed != 0 &&
        ::GetTokenInformation(token, TokenUser, tokenBuffer.data(), needed, &needed) != FALSE;
    ::CloseHandle(token);
    const bool ownerMatches = tokenRead &&
        ::EqualSid(owner, reinterpret_cast<TOKEN_USER*>(tokenBuffer.data())->User.Sid);
    ::LocalFree(existingDescriptor);
    if (!ownerMatches) {
        error = "Configuration path is not owned by the current Windows user";
        return false;
    }

    PSECURITY_DESCRIPTOR privateDescriptor = nullptr;
    if (!::ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:P(A;;FA;;;OW)", SDDL_REVISION_1, &privateDescriptor, nullptr)) {
        error = "Cannot construct owner-only Windows ACL";
        return false;
    }
    BOOL present = FALSE, defaulted = FALSE;
    PACL privateAcl = nullptr;
    const BOOL extracted = ::GetSecurityDescriptorDacl(
        privateDescriptor, &present, &privateAcl, &defaulted);
    const DWORD applied = extracted && present
        ? ::SetNamedSecurityInfoW(const_cast<LPWSTR>(path.c_str()), objectType,
            DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
            nullptr, nullptr, privateAcl, nullptr)
        : ERROR_INVALID_ACL;
    ::LocalFree(privateDescriptor);
    if (applied != ERROR_SUCCESS) {
        error = "Cannot apply owner-only Windows ACL; Win32 error " + std::to_string(applied);
        return false;
    }

    PSECURITY_DESCRIPTOR verifiedDescriptor = nullptr;
    PACL verifiedAcl = nullptr;
    const DWORD verifyResult = ::GetNamedSecurityInfoW(
        const_cast<LPWSTR>(path.c_str()), objectType,
        DACL_SECURITY_INFORMATION, nullptr, nullptr, &verifiedAcl, nullptr, &verifiedDescriptor);
    ACL_SIZE_INFORMATION aclInfo{};
    void* acePointer = nullptr;
    const bool hasSingleAce = verifyResult == ERROR_SUCCESS && verifiedAcl &&
        ::GetAclInformation(verifiedAcl, &aclInfo, sizeof(aclInfo), AclSizeInformation) &&
        aclInfo.AceCount == 1 && ::GetAce(verifiedAcl, 0, &acePointer);
    PSID ownerRightsSid = nullptr;
    const bool ownerRightsSidReady =
        ::ConvertStringSidToSidW(L"S-1-3-4", &ownerRightsSid) != FALSE;
    const auto* allowedAce = hasSingleAce
        ? static_cast<ACCESS_ALLOWED_ACE*>(acePointer) : nullptr;
    const bool exactOwnerAce = ownerRightsSidReady && allowedAce &&
        allowedAce->Header.AceType == ACCESS_ALLOWED_ACE_TYPE &&
        (allowedAce->Mask & FILE_ALL_ACCESS) == FILE_ALL_ACCESS &&
        ::EqualSid(reinterpret_cast<PSID>(const_cast<DWORD*>(&allowedAce->SidStart)), ownerRightsSid);
    if (ownerRightsSid) ::LocalFree(ownerRightsSid);
    if (verifiedDescriptor) ::LocalFree(verifiedDescriptor);
    const bool verified = hasSingleAce && exactOwnerAce;
    if (!verified) {
        error = "Owner-only Windows ACL verification failed";
        return false;
    }
    return true;
}
#endif

bool EnsurePrivateStorageDirectory(const std::filesystem::path& directory, std::string& error) {
    if (directory.empty()) {
        error = "Configuration storage requires an explicit dedicated directory";
        return false;
    }
    const auto target = directory;
#if defined(_WIN32)
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    std::vector<unsigned char> ownerBuffer;
    if (!BuildCurrentUserOwnerOnlyDescriptor(descriptor, ownerBuffer)) {
        error = "Cannot construct current-user-owned storage directory ACL";
        return false;
    }
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.lpSecurityDescriptor = descriptor;
    attributes.bInheritHandle = FALSE;
    const BOOL created = ::CreateDirectoryW(target.c_str(), &attributes);
    const DWORD createError = created ? ERROR_SUCCESS : ::GetLastError();
    ::LocalFree(descriptor);
    if (!created && createError != ERROR_ALREADY_EXISTS) {
        error = "Cannot create private configuration directory; Win32 error " + std::to_string(createError);
        return false;
    }
    const DWORD onDisk = ::GetFileAttributesW(target.c_str());
    if (onDisk == INVALID_FILE_ATTRIBUTES || (onDisk & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
        (onDisk & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        error = "Configuration storage path is not a real directory";
        return false;
    }
    return ApplyOwnerOnlyAcl(target, SE_FILE_OBJECT, error);
#else
    if (::mkdir(target.c_str(), S_IRWXU) != 0 && errno != EEXIST) {
        error = "Cannot create configuration directory with owner-only permissions (errno " +
                std::to_string(errno) + ")";
        return false;
    }
    struct stat linkInfo{};
    if (::lstat(target.c_str(), &linkInfo) != 0 || !S_ISDIR(linkInfo.st_mode) ||
        S_ISLNK(linkInfo.st_mode) || linkInfo.st_uid != ::geteuid() ||
        ::chmod(target.c_str(), S_IRWXU) != 0 ||
        ::lstat(target.c_str(), &linkInfo) != 0 || !S_ISDIR(linkInfo.st_mode) ||
        S_ISLNK(linkInfo.st_mode) || linkInfo.st_uid != ::geteuid()) {
        error = "Configuration storage path is not a real private directory owned by the current user";
        return false;
    }
    const int directoryFd = ::open(target.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW
#ifdef O_CLOEXEC
                                   | O_CLOEXEC
#endif
                                   );
    if (directoryFd < 0) {
        error = "Cannot open configuration directory without following links";
        return false;
    }
    struct stat info{};
    const bool initialValid = ::fstat(directoryFd, &info) == 0 &&
        S_ISDIR(info.st_mode) && info.st_uid == ::geteuid();
    const bool restricted = initialValid && ::fchmod(directoryFd, S_IRWXU) == 0 &&
        ::fstat(directoryFd, &info) == 0 && S_ISDIR(info.st_mode) &&
        info.st_uid == ::geteuid() && (info.st_mode & 0777) == 0700;
    ::close(directoryFd);
    if (!restricted) {
        error = "Configuration directory owner-only permission verification failed";
        return false;
    }
    return true;
#endif
}


bool ValidatePrivateConfigurationFile(const std::filesystem::path& path, std::string& error);

bool RejectUnsafeExistingConfigurationFile(const std::filesystem::path& path, std::string& error) {
#if defined(_WIN32)
    const DWORD attributes = ::GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        const DWORD code = ::GetLastError();
        if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND) return true;
        error = "Cannot inspect existing configuration path; Win32 error " + std::to_string(code);
        return false;
    }
    if ((attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0) {
        error = "Refusing a directory or reparse-point configuration file path";
        return false;
    }
#else
    struct stat info{};
    if (::lstat(path.c_str(), &info) != 0) {
        if (errno == ENOENT) return true;
        error = "Cannot inspect existing configuration path (errno " + std::to_string(errno) + ")";
        return false;
    }
    if (!S_ISREG(info.st_mode) || S_ISLNK(info.st_mode) ||
        info.st_uid != ::geteuid() || info.st_nlink != 1) {
        error = "Refusing a non-regular, linked, or foreign-owned configuration file";
        return false;
    }
#endif
    return ValidatePrivateConfigurationFile(path, error);
}

bool ValidatePrivateConfigurationFile(const std::filesystem::path& path, std::string& error) {
#if defined(_WIN32)
    const DWORD attributes = ::GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES ||
        (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0) {
        error = "Configuration file is missing, not regular, or is a reparse point";
        return false;
    }
    return ApplyOwnerOnlyAcl(path, SE_FILE_OBJECT, error);
#else
    struct stat linkInfo{};
    if (::lstat(path.c_str(), &linkInfo) != 0 || !S_ISREG(linkInfo.st_mode) ||
        S_ISLNK(linkInfo.st_mode) || linkInfo.st_uid != ::geteuid() || linkInfo.st_nlink != 1) {
        error = "Configuration file is missing, linked, non-regular, or not owned by the current user";
        return false;
    }
    // Normalize owner-owned legacy files before opening so even mode 000
    // can be repaired; the no-follow descriptor is verified immediately after.
    if (::chmod(path.c_str(), S_IRUSR | S_IWUSR) != 0 ||
        ::lstat(path.c_str(), &linkInfo) != 0 || !S_ISREG(linkInfo.st_mode) ||
        S_ISLNK(linkInfo.st_mode) || linkInfo.st_uid != ::geteuid() || linkInfo.st_nlink != 1) {
        error = "Cannot normalize or verify the private configuration file";
        return false;
    }
    const int fileFd = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW
#ifdef O_CLOEXEC
                              | O_CLOEXEC
#endif
                              );
    if (fileFd < 0) {
        error = "Cannot open configuration file without following links";
        return false;
    }
    struct stat info{};
    const bool initialValid = ::fstat(fileFd, &info) == 0 && S_ISREG(info.st_mode) &&
        info.st_uid == ::geteuid() && info.st_nlink == 1;
    const bool restricted = initialValid && ::fchmod(fileFd, S_IRUSR | S_IWUSR) == 0 &&
        ::fstat(fileFd, &info) == 0 && S_ISREG(info.st_mode) &&
        info.st_uid == ::geteuid() && info.st_nlink == 1 && (info.st_mode & 0777) == 0600;
    ::close(fileFd);
    if (!restricted) {
        error = "Configuration file owner-only permission verification failed";
        return false;
    }
    return true;
#endif
}

bool WritePrivateConfigurationFile(const std::filesystem::path& path,
                                   const std::string& bytes, std::string& error) {
#if defined(_WIN32)
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    std::vector<unsigned char> ownerBuffer;
    if (!BuildCurrentUserOwnerOnlyDescriptor(descriptor, ownerBuffer)) {
        error = "Cannot construct current-user-owned temporary configuration file ACL";
        return false;
    }
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.lpSecurityDescriptor = descriptor;
    attributes.bInheritHandle = FALSE;
    HANDLE file = ::CreateFileW(path.c_str(), GENERIC_WRITE | WRITE_DAC | READ_CONTROL,
        0, &attributes, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    ::LocalFree(descriptor);
    if (file == INVALID_HANDLE_VALUE) {
        error = "Cannot create private temporary configuration file; Win32 error " + std::to_string(::GetLastError());
        return false;
    }
    std::size_t offset = 0;
    bool ok = true;
    while (offset < bytes.size()) {
        const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(
            bytes.size() - offset, static_cast<std::size_t>(MAXDWORD)));
        DWORD written = 0;
        if (!::WriteFile(file, bytes.data() + offset, chunk, &written, nullptr) || written == 0) {
            ok = false;
            break;
        }
        offset += written;
    }
    const DWORD closeError = ::GetLastError();
    ::CloseHandle(file);
    if (!ok) {
        error = "Failed writing private temporary configuration file; Win32 error " + std::to_string(closeError);
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        return false;
    }
    return ValidatePrivateConfigurationFile(path, error);
#else
    const int descriptor = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW
#ifdef O_CLOEXEC
                                   | O_CLOEXEC
#endif
                                   , S_IRUSR | S_IWUSR);
    if (descriptor < 0) {
        error = "Cannot create private temporary configuration file (errno " + std::to_string(errno) + ")";
        return false;
    }
    struct stat info{};
    bool ok = ::fstat(descriptor, &info) == 0 && S_ISREG(info.st_mode) &&
              info.st_uid == ::geteuid() && info.st_nlink == 1 &&
              ::fchmod(descriptor, S_IRUSR | S_IWUSR) == 0 &&
              ::fstat(descriptor, &info) == 0 && (info.st_mode & 0777) == 0600;
    std::size_t offset = 0;
    while (ok && offset < bytes.size()) {
        const auto written = ::write(descriptor, bytes.data() + offset, bytes.size() - offset);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) { ok = false; break; }
        offset += static_cast<std::size_t>(written);
    }
    const int closeResult = ::close(descriptor);
    if (!ok || closeResult != 0 || !ValidatePrivateConfigurationFile(path, error)) {
        if (error.empty()) error = "Failed writing or verifying private temporary configuration file";
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        return false;
    }
    return true;
#endif
}

class CrossProcessFileLock {
#if defined(_WIN32)
    HANDLE handle_{INVALID_HANDLE_VALUE};
    OVERLAPPED overlapped_{};
#else
    int descriptor_{-1};
#endif
public:
    explicit CrossProcessFileLock(const std::string& lockPath) {
#if defined(_WIN32)
        PSECURITY_DESCRIPTOR lockDescriptor = nullptr;
        std::vector<unsigned char> lockOwnerBuffer;
        if (BuildCurrentUserOwnerOnlyDescriptor(lockDescriptor, lockOwnerBuffer)) {
            SECURITY_ATTRIBUTES lockAttributes{};
            lockAttributes.nLength = sizeof(lockAttributes);
            lockAttributes.lpSecurityDescriptor = lockDescriptor;
            lockAttributes.bInheritHandle = FALSE;
            handle_ = ::CreateFileW(std::filesystem::path(lockPath).c_str(),
                GENERIC_READ | GENERIC_WRITE | READ_CONTROL | WRITE_DAC,
                FILE_SHARE_READ | FILE_SHARE_WRITE, &lockAttributes, OPEN_ALWAYS,
                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
            ::LocalFree(lockDescriptor);
        }
        std::string lockAclError;
        const DWORD lockAttributesOnDisk = handle_ != INVALID_HANDLE_VALUE
            ? ::GetFileAttributesW(std::filesystem::path(lockPath).c_str()) : INVALID_FILE_ATTRIBUTES;
        if (handle_ != INVALID_HANDLE_VALUE &&
            (lockAttributesOnDisk == INVALID_FILE_ATTRIBUTES ||
             (lockAttributesOnDisk & FILE_ATTRIBUTE_REPARSE_POINT) != 0 ||
             !ApplyOwnerOnlyAcl(std::filesystem::path(lockPath), SE_FILE_OBJECT, lockAclError) ||
             !::LockFileEx(handle_, LOCKFILE_EXCLUSIVE_LOCK, 0, MAXDWORD, MAXDWORD, &overlapped_))) {
            ::CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
        }
#else
        descriptor_ = ::open(lockPath.c_str(), O_CREAT | O_RDWR | O_NOFOLLOW
#ifdef O_CLOEXEC
                             | O_CLOEXEC
#endif
                             , S_IRUSR | S_IWUSR);
        if (descriptor_ >= 0) {
            struct stat lockInfo{};
            if (::fstat(descriptor_, &lockInfo) != 0 || !S_ISREG(lockInfo.st_mode) ||
                lockInfo.st_uid != ::geteuid() || lockInfo.st_nlink != 1 ||
                ::fchmod(descriptor_, S_IRUSR | S_IWUSR) != 0 ||
                ::fstat(descriptor_, &lockInfo) != 0 || (lockInfo.st_mode & 0777) != 0600) {
                ::close(descriptor_);
                descriptor_ = -1;
            }
        }
        if (descriptor_ >= 0 && ::flock(descriptor_, LOCK_EX) != 0) {
            ::close(descriptor_);
            descriptor_ = -1;
        }
#endif
    }
    ~CrossProcessFileLock() {
#if defined(_WIN32)
        if (handle_ != INVALID_HANDLE_VALUE) {
            ::UnlockFileEx(handle_, 0, MAXDWORD, MAXDWORD, &overlapped_);
            ::CloseHandle(handle_);
        }
#else
        if (descriptor_ >= 0) {
            ::flock(descriptor_, LOCK_UN);
            ::close(descriptor_);
        }
#endif
    }
    CrossProcessFileLock(const CrossProcessFileLock&) = delete;
    CrossProcessFileLock& operator=(const CrossProcessFileLock&) = delete;
    bool Acquired() const noexcept {
#if defined(_WIN32)
        return handle_ != INVALID_HANDLE_VALUE;
#else
        return descriptor_ >= 0;
#endif
    }
};

bool FlushFileToStorage(const std::filesystem::path& path, std::string& error) {
#if defined(_WIN32)
    HANDLE handle = ::CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ,
                                   nullptr, OPEN_EXISTING,
                                   FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        error = "CreateFileW failed while flushing temporary configuration";
        return false;
    }
    BY_HANDLE_FILE_INFORMATION fileInfo{};
    const bool regularFile = ::GetFileInformationByHandle(handle, &fileInfo) &&
        (fileInfo.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == 0;
    const BOOL ok = regularFile && ::FlushFileBuffers(handle);
    const DWORD code = ok ? ERROR_SUCCESS : ::GetLastError();
    ::CloseHandle(handle);
    if (!ok) {
        error = "FlushFileBuffers failed with Win32 error " + std::to_string(code);
        return false;
    }
    return true;
#else
    const int fd = ::open(path.c_str(), O_RDWR | O_NOFOLLOW
#ifdef O_CLOEXEC
                          | O_CLOEXEC
#endif
                          );
    if (fd < 0) {
        error = "open failed while flushing temporary configuration";
        return false;
    }
    struct stat info{};
    const bool regularFile = ::fstat(fd, &info) == 0 && S_ISREG(info.st_mode) &&
        info.st_uid == ::geteuid() && info.st_nlink == 1 &&
        (info.st_mode & 0777) == 0600;
    const int result = regularFile ? ::fsync(fd) : -1;
    const int savedErrno = regularFile ? errno : EPERM;
    ::close(fd);
    if (result != 0) {
        error = "fsync failed with errno " + std::to_string(savedErrno);
        return false;
    }
    return true;
#endif
}

bool FlushDirectory(const std::filesystem::path& directory, std::string& error) {
#if defined(_WIN32)
    (void)directory;
    (void)error;
    // MOVEFILE_WRITE_THROUGH is used for the replacement operation on Windows.
    return true;
#else
    const auto actualDirectory = directory.empty() ? std::filesystem::path(".") : directory;
    const int fd = ::open(actualDirectory.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW
#ifdef O_CLOEXEC
                          | O_CLOEXEC
#endif
                          );
    if (fd < 0) {
        error = "Cannot open configuration directory for fsync";
        return false;
    }
    const int result = ::fsync(fd);
    const int savedErrno = errno;
    ::close(fd);
    if (result != 0) {
        error = "Directory fsync failed with errno " + std::to_string(savedErrno);
        return false;
    }
    return true;
#endif
}

std::string LegacyChecksum(std::string_view bytes) {
    std::uint64_t hash = 14695981039346656037ull;
    for (const unsigned char byte : bytes) {
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    char buffer[16]{};
    const auto converted = std::to_chars(buffer, buffer + sizeof(buffer), hash, 16);
    std::string result(16 - static_cast<std::size_t>(converted.ptr - buffer), '0');
    result.append(buffer, converted.ptr);
    return result;
}

ConfigurationResult<ConfigurationSnapshot> ParseSnapshotFile(const std::string& data,
    const std::string& path,const std::string& authenticationBinding,const std::shared_ptr<ConfigurationAuthenticator>& authenticator) {
    ConfigurationSnapshot snapshot;
    std::string_view payload(data);
    constexpr std::string_view legacyAtomicHeader = "# GPLATFORM_ATOMIC_V1 checksum=";
    bool legacyAtomicEnvelope = false;
    if (payload.substr(0, legacyAtomicHeader.size()) == legacyAtomicHeader) {
        const auto newline = payload.find('\n');
        if (newline == std::string_view::npos)
            return ConfigurationResult<ConfigurationSnapshot>::Failure(
                ConfigurationErrorCode::Corrupt, "Legacy atomic configuration header is malformed", path);
        const auto expected = payload.substr(legacyAtomicHeader.size(), newline - legacyAtomicHeader.size());
        const auto legacyPayload = payload.substr(newline + 1);
        if (expected.size() != 16 || expected != LegacyChecksum(legacyPayload))
            return ConfigurationResult<ConfigurationSnapshot>::Failure(
                ConfigurationErrorCode::Corrupt, "Legacy atomic configuration checksum is invalid", path);
        payload = legacyPayload;
        legacyAtomicEnvelope = true;
        snapshot.format_version = 0;
    }
    constexpr std::string_view authenticationMarker = "\nGPCS3-AUTH-HMAC-SHA256-V1=";
    const auto authenticationTrailer = payload.rfind(authenticationMarker);
    if(authenticationTrailer!=std::string_view::npos) {
        if(!authenticator)return ConfigurationResult<ConfigurationSnapshot>::Failure(
            ConfigurationErrorCode::Security,"Authenticated configuration requires its protected-key authenticator",path);
        const auto tag=payload.substr(authenticationTrailer+authenticationMarker.size());
        auto verified=authenticator->Verify(3,authenticationBinding,payload.substr(0,authenticationTrailer),tag);
        if(!verified)return ConfigurationResult<ConfigurationSnapshot>::Failure(
            ConfigurationErrorCode::Security,"Configuration HMAC authentication failed",path);
        payload=payload.substr(0,authenticationTrailer);
        snapshot.authentication_upgrade_required=false;
    } else if(authenticator) {
        snapshot.authentication_upgrade_required=true;
    }
    const bool hasVersionThreeHeader = payload.substr(0, kSnapshotHeaderV3.size()) == kSnapshotHeaderV3;
    constexpr std::string_view integrityMarker = "\nGPCS3-INTEGRITY-SHA256-V1=";
    if (hasVersionThreeHeader) {
        const auto trailer = payload.rfind(integrityMarker);
        if (trailer == std::string_view::npos) {
            snapshot.integrity_upgrade_required = true;
        } else {
            const auto suppliedDigest = payload.substr(trailer + integrityMarker.size());
            const auto calculatedDigest = Integrity::Sha256Hex(payload.substr(0, trailer));
            if (suppliedDigest.size() != 64 || suppliedDigest != calculatedDigest)
                return ConfigurationResult<ConfigurationSnapshot>::Failure(
                    ConfigurationErrorCode::Corrupt, "Configuration snapshot integrity verification failed", path);
            payload = payload.substr(0, trailer);
            snapshot.integrity_upgrade_required = false;
        }
    } else {
        snapshot.integrity_upgrade_required = true;
    }
    const bool versionThree = payload.substr(0, kSnapshotHeaderV3.size()) == kSnapshotHeaderV3;
    const bool versionTwo = payload.substr(0, kSnapshotHeader.size()) == kSnapshotHeader;
    const bool versionOne = payload.substr(0, kSnapshotHeaderV1.size()) == kSnapshotHeaderV1;
    if (!versionThree && !versionTwo && !versionOne) {
        constexpr std::string_view legacyTypedHeader = "# GPlatform Configuration v1\n";
        if (legacyAtomicEnvelope || payload.substr(0, legacyTypedHeader.size()) == legacyTypedHeader ||
            payload.substr(0, kSnapshotHeader.size()) != kSnapshotHeader)
            snapshot.format_version = 0;
    }
    if (versionThree || versionTwo || versionOne) {
        const auto headerSize = versionThree ? kSnapshotHeaderV3.size() :
                                (versionTwo ? kSnapshotHeader.size() : kSnapshotHeaderV1.size());
        auto lineStart = headerSize;
        const auto revisionEnd = payload.find('\n', lineStart);
        if (revisionEnd == std::string_view::npos || revisionEnd == lineStart)
            return ConfigurationResult<ConfigurationSnapshot>::Failure(ConfigurationErrorCode::Corrupt, "Snapshot revision metadata is malformed", path);
        std::uint64_t revision{};
        const auto revisionToken = payload.substr(lineStart, revisionEnd - lineStart);
        const auto revisionParsed = std::from_chars(revisionToken.data(), revisionToken.data() + revisionToken.size(), revision);
        if (revisionParsed.ec != std::errc{} || revisionParsed.ptr != revisionToken.data() + revisionToken.size())
            return ConfigurationResult<ConfigurationSnapshot>::Failure(ConfigurationErrorCode::Corrupt, "Snapshot revision metadata is invalid", path);
        snapshot.revision = revision;
        lineStart = revisionEnd + 1;
        if (versionTwo || versionThree) {
            const auto versionEnd = payload.find('\n', lineStart);
            if (versionEnd == std::string_view::npos || versionEnd == lineStart)
                return ConfigurationResult<ConfigurationSnapshot>::Failure(ConfigurationErrorCode::Corrupt, "Snapshot format version metadata is malformed", path);
            unsigned formatVersion{};
            const auto versionToken = payload.substr(lineStart, versionEnd - lineStart);
            const auto versionParsed = std::from_chars(versionToken.data(), versionToken.data() + versionToken.size(), formatVersion);
            if (versionParsed.ec != std::errc{} || versionParsed.ptr != versionToken.data() + versionToken.size() || formatVersion == 0)
                return ConfigurationResult<ConfigurationSnapshot>::Failure(ConfigurationErrorCode::Corrupt, "Snapshot format version metadata is invalid", path);
            snapshot.format_version = formatVersion;
            lineStart = versionEnd + 1;
        }
        if (versionThree) {
            const auto metadataSizeEnd = payload.find('\n', lineStart);
            if (metadataSizeEnd == std::string_view::npos || metadataSizeEnd == lineStart)
                return ConfigurationResult<ConfigurationSnapshot>::Failure(ConfigurationErrorCode::Corrupt, "Snapshot metadata length is malformed", path);
            std::size_t metadataSize{};
            const auto sizeToken = payload.substr(lineStart, metadataSizeEnd - lineStart);
            const auto sizeParsed = std::from_chars(sizeToken.data(), sizeToken.data() + sizeToken.size(), metadataSize);
            lineStart = metadataSizeEnd + 1;
            if (sizeParsed.ec != std::errc{} || sizeParsed.ptr != sizeToken.data() + sizeToken.size() ||
                metadataSize > kMaximumConfigurationFileBytes || metadataSize > payload.size() - lineStart)
                return ConfigurationResult<ConfigurationSnapshot>::Failure(ConfigurationErrorCode::Corrupt, "Snapshot metadata length is invalid", path);
            ConfigurationDeserializer metadataDeserializer;
            auto metadata = metadataDeserializer.Deserialize(payload.substr(lineStart, metadataSize));
            if (!metadata) return metadata.Error();
            for (const auto& [key, value] : metadata.Value()) {
                const auto* textValue = std::get_if<std::string>(&value.Data());
                if (!textValue) return ConfigurationResult<ConfigurationSnapshot>::Failure(ConfigurationErrorCode::Corrupt, "Snapshot metadata value is not a string", path);
                if (key == "active_profile") snapshot.active_profile = *textValue;
                else if (key.rfind("source:", 0) == 0) snapshot.value_sources.emplace(key.substr(7), *textValue);
                else if (key.rfind("secret:", 0) == 0 && *textValue == "1")
                    snapshot.secret_keys.push_back(key.substr(7));
            }
            lineStart += metadataSize;
        }
        payload.remove_prefix(lineStart);
    }
    ConfigurationDeserializer deserializer;
    auto values = deserializer.Deserialize(payload);
    if (!values) return values.Error();
    snapshot.values = std::move(values.Value());
    return snapshot;
}

class FileStore final : public ConfigurationStore, public AuthenticatedConfigurationStoreCapability {
    std::string path_;
    ConfigurationSaveFaultInjector faultInjector_;
    std::shared_ptr<ConfigurationSecretProtector> secretProtector_;
    std::shared_ptr<ConfigurationAuthenticator> authenticator_;
    std::shared_ptr<const AuthenticatedStoreToken> authenticated_store_token_;
    ConfigurationResult<void> Checkpoint(ConfigurationSaveStage stage) {
        if (faultInjector_ && faultInjector_(stage)) return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Io, "Configuration save interrupted by injected fault", path_);
        return ConfigurationResult<void>::Success();
    }

    ConfigurationResult<ConfigurationSnapshot> ReadOne(const std::string& filePath) {
        std::string permissionError;
        if (!EnsurePrivateStorageDirectory(std::filesystem::path(filePath).parent_path(), permissionError) ||
            !ValidatePrivateConfigurationFile(filePath, permissionError)) {
            return ConfigurationResult<ConfigurationSnapshot>::Failure(
                ConfigurationErrorCode::Security, permissionError, filePath);
        }
        std::string data;
#if defined(_WIN32)
        HANDLE input = ::CreateFileW(std::filesystem::path(filePath).c_str(), GENERIC_READ,
            FILE_SHARE_READ, nullptr, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (input == INVALID_HANDLE_VALUE) {
            return ConfigurationResult<ConfigurationSnapshot>::Failure(
                ConfigurationErrorCode::Io, "Cannot open configuration file", filePath);
        }
        BY_HANDLE_FILE_INFORMATION fileInfo{};
        LARGE_INTEGER fileSize{};
        const bool safeFile = ::GetFileInformationByHandle(input, &fileInfo) &&
            (fileInfo.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == 0 &&
            ::GetFileSizeEx(input, &fileSize) && fileSize.QuadPart >= 0 &&
            static_cast<std::uint64_t>(fileSize.QuadPart) <= kMaximumConfigurationFileBytes;
        if (!safeFile) {
            ::CloseHandle(input);
            return ConfigurationResult<ConfigurationSnapshot>::Failure(
                ConfigurationErrorCode::Security, "Opened configuration handle is not a safe regular file", filePath);
        }
        data.resize(static_cast<std::size_t>(fileSize.QuadPart));
        std::size_t offset = 0;
        while (offset < data.size()) {
            const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(
                data.size() - offset, static_cast<std::size_t>(MAXDWORD)));
            DWORD read = 0;
            if (!::ReadFile(input, data.data() + offset, chunk, &read, nullptr) || read == 0) {
                ::CloseHandle(input);
                return ConfigurationResult<ConfigurationSnapshot>::Failure(
                    ConfigurationErrorCode::Io, "Failed or incomplete read of configuration file", filePath);
            }
            offset += read;
        }
        char extra{};
        DWORD extraRead = 0;
        const BOOL extraOk = ::ReadFile(input, &extra, 1, &extraRead, nullptr);
        ::CloseHandle(input);
        if (!extraOk || extraRead != 0) {
            return ConfigurationResult<ConfigurationSnapshot>::Failure(
                ConfigurationErrorCode::Corrupt, "Configuration file changed while being read", filePath);
        }
#else
        const int input = ::open(filePath.c_str(), O_RDONLY | O_NOFOLLOW
#ifdef O_CLOEXEC
                                 | O_CLOEXEC
#endif
                                 );
        if (input < 0) {
            return ConfigurationResult<ConfigurationSnapshot>::Failure(
                ConfigurationErrorCode::Io, "Cannot open configuration file without following links", filePath);
        }
        struct stat fileInfo{};
        if (::fstat(input, &fileInfo) != 0 || !S_ISREG(fileInfo.st_mode) ||
            fileInfo.st_uid != ::geteuid() || fileInfo.st_nlink != 1 ||
            (fileInfo.st_mode & 0777) != 0600 || fileInfo.st_size < 0 ||
            static_cast<std::uint64_t>(fileInfo.st_size) > kMaximumConfigurationFileBytes) {
            ::close(input);
            return ConfigurationResult<ConfigurationSnapshot>::Failure(
                ConfigurationErrorCode::Security, "Opened configuration file failed owner-only verification", filePath);
        }
        data.resize(static_cast<std::size_t>(fileInfo.st_size));
        std::size_t offset = 0;
        while (offset < data.size()) {
            const auto count = ::read(input, data.data() + offset, data.size() - offset);
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) {
                ::close(input);
                return ConfigurationResult<ConfigurationSnapshot>::Failure(
                    ConfigurationErrorCode::Io, "Failed or incomplete read of configuration file", filePath);
            }
            offset += static_cast<std::size_t>(count);
        }
        char extra{};
        ssize_t extraRead;
        do { extraRead = ::read(input, &extra, 1); } while (extraRead < 0 && errno == EINTR);
        ::close(input);
        if (extraRead != 0) {
            return ConfigurationResult<ConfigurationSnapshot>::Failure(
                ConfigurationErrorCode::Corrupt, "Configuration file changed while being read", filePath);
        }
#endif
        auto parsed = ParseSnapshotFile(data, filePath, path_, authenticator_);
        if (!parsed) return parsed.Error();
        // Detect the previous explicit DPAPI envelope by its authenticated
        // format marker, not by guessing from a configuration key name.
        for (const auto& [key, value] : parsed.Value().values) {
            const auto* textValue = std::get_if<std::string>(&value.Data());
            if (textValue && textValue->rfind("dpapi:v1:", 0) == 0) {
                parsed.Value().secret_keys.push_back(key);
                parsed.Value().secret_rotation_required = true;
            }
        }
        std::sort(parsed.Value().secret_keys.begin(), parsed.Value().secret_keys.end());
        parsed.Value().secret_keys.erase(
            std::unique(parsed.Value().secret_keys.begin(), parsed.Value().secret_keys.end()),
            parsed.Value().secret_keys.end());
        struct ParsedSecretsWiper {
            ConfigurationSnapshot& snapshot;
            ~ParsedSecretsWiper() {
                for (const auto& key : snapshot.secret_keys) {
                    const auto found = snapshot.values.find(key);
                    if (found != snapshot.values.end())
                        ConfigurationSecretValue::SecureErase(found->second);
                }
            }
        } parsedSecretsWiper{parsed.Value()};
        if (!parsed.Value().secret_keys.empty() && !secretProtector_) {
            return ConfigurationResult<ConfigurationSnapshot>::Failure(
                ConfigurationErrorCode::Security, "Secret protector is unavailable; refusing to expose persisted secrets", filePath);
        }
        ConfigurationDeserializer secretDeserializer;
        for (const auto& key : parsed.Value().secret_keys) {
            const auto found = parsed.Value().values.find(key);
            if (found == parsed.Value().values.end()) {
                return ConfigurationResult<ConfigurationSnapshot>::Failure(
                    ConfigurationErrorCode::Corrupt, "Secret metadata references a missing value", key);
            }
            const auto* envelope = std::get_if<std::string>(&found->second.Data());
            if (!envelope) {
                return ConfigurationResult<ConfigurationSnapshot>::Failure(
                    ConfigurationErrorCode::Corrupt, "Protected secret payload is not a string envelope", key);
            }
            if (envelope->rfind("gpcs-secret:v1:android-keystore-aes-gcm-v1:", 0) == 0)
                parsed.Value().secret_rotation_required = true;
            auto plaintext = secretProtector_->Unprotect(*envelope);
            if (!plaintext) return plaintext.Error();
            struct PlaintextWiper {
                std::string& value;
                ~PlaintextWiper() {
                    volatile char* bytes = value.empty() ? nullptr : value.data();
                    for (std::size_t i = 0; i < value.size(); ++i) bytes[i] = '\0';
                }
            } wipe{plaintext.Value()};
            auto decoded = secretDeserializer.Deserialize(plaintext.Value());
            if (!decoded || decoded.Value().find("value") == decoded.Value().end()) {
                return ConfigurationResult<ConfigurationSnapshot>::Failure(
                    ConfigurationErrorCode::Corrupt, "Decrypted secret payload is malformed", key);
            }
            struct DecodedValueWiper {
                ConfigurationValue::Object& values;
                ~DecodedValueWiper() {
                    for (auto& entry : values)
                        ConfigurationSecretValue::SecureErase(entry.second);
                }
            } decodedWiper{decoded.Value()};
            const auto binding = decoded.Value().find("key");
            if (binding == decoded.Value().end()) {
                // Older protected payloads did not bind ciphertext to its setting path.
                // Accept them only for one-time migration and immediately rewrite them.
                if (decoded.Value().size() != 1) {
                    return ConfigurationResult<ConfigurationSnapshot>::Failure(
                        ConfigurationErrorCode::Corrupt, "Legacy protected secret payload is malformed", key);
                }
                parsed.Value().secret_rotation_required = true;
            } else {
                const auto* boundKey = std::get_if<std::string>(&binding->second.Data());
                if (!boundKey || *boundKey != key || decoded.Value().size() != 2) {
                    return ConfigurationResult<ConfigurationSnapshot>::Failure(
                        ConfigurationErrorCode::Security, "Protected secret is bound to a different configuration path", key);
                }
            }
            parsed.Value().values.insert_or_assign(key, decoded.Value().at("value"));
        }
        return parsed;
    }

public:
    explicit FileStore(std::string path, ConfigurationSaveFaultInjector faultInjector,
        std::shared_ptr<ConfigurationSecretProtector> secretProtector,
        std::shared_ptr<ConfigurationAuthenticator> authenticator,
        std::shared_ptr<const AuthenticatedStoreToken> authenticatedStoreToken)
        : path_(std::move(path)), faultInjector_(std::move(faultInjector)),
          secretProtector_(secretProtector ? std::move(secretProtector) : CreatePlatformSecretProtector()),
          authenticator_(std::move(authenticator)),
          authenticated_store_token_(std::move(authenticatedStoreToken)) {}
    bool RequiresAuthenticatedIntegrity() const noexcept override { return true; }
    bool SupportsAuthenticatedIntegrity() const noexcept override {
        return authenticator_&&authenticator_->IsInitialized();
    }
    std::shared_ptr<const AuthenticatedStoreToken> AuthenticatedToken() const noexcept override {
        return authenticated_store_token_;
    }
    void AttachAuthenticatedToken(std::shared_ptr<const AuthenticatedStoreToken> token) {
        authenticated_store_token_ = std::move(token);
    }

    ConfigurationResult<ConfigurationSnapshot> Load() override {
        auto report = LoadWithReport();
        if (!report) return report.Error();
        return std::move(report.Value().snapshot);
    }

    ConfigurationResult<ConfigurationRecoveryReport> LoadWithReport() override {
        auto preparedDirectory = Platform::PreparePrivateDirectory(std::filesystem::path(path_).parent_path());
        if (!preparedDirectory) return preparedDirectory.Error();
        std::string permissionError;
        if (!EnsurePrivateStorageDirectory(std::filesystem::path(path_).parent_path(), permissionError) ||
            !RejectUnsafeExistingConfigurationFile(path_, permissionError) ||
            !RejectUnsafeExistingConfigurationFile(path_ + ".bak", permissionError)) {
            return ConfigurationResult<ConfigurationRecoveryReport>::Failure(
                ConfigurationErrorCode::Security, permissionError, path_);
        }

        auto primary = ReadOne(path_);
        auto backup = ReadOne(path_ + ".bak");
        ConfigurationRecoveryReport report;
        report.candidates.push_back(primary
            ? ConfigurationRecoveryCandidateReport{"primary", true, primary.Value().revision,
                ConfigurationErrorCode::None, {}}
            : ConfigurationRecoveryCandidateReport{"primary", false, 0,
                primary.Error().code, primary.Error().message});
        report.candidates.push_back(backup
            ? ConfigurationRecoveryCandidateReport{"backup", true, backup.Value().revision,
                ConfigurationErrorCode::None, {}}
            : ConfigurationRecoveryCandidateReport{"backup", false, 0,
                backup.Error().code, backup.Error().message});

        if (primary && backup) {
            const bool backupIsNewer = backup.Value().revision > primary.Value().revision;
            const bool revisionsEqual = backup.Value().revision == primary.Value().revision;
            if (backupIsNewer) {
                report.snapshot = std::move(backup.Value());
                report.selected_candidate = "backup";
                report.selection_reason = "backup_has_highest_valid_revision";
            } else {
                report.snapshot = std::move(primary.Value());
                report.selected_candidate = "primary";
                report.selection_reason = revisionsEqual
                    ? "equal_revision_primary_preferred" : "primary_has_highest_valid_revision";
            }
            return report;
        }
        if (primary) {
            report.snapshot = std::move(primary.Value());
            report.selected_candidate = "primary";
            report.selection_reason = "only_primary_candidate_is_valid";
            return report;
        }
        if (backup) {
            report.snapshot = std::move(backup.Value());
            report.selected_candidate = "backup";
            report.selection_reason = "primary_rejected_backup_is_valid";
            return report;
        }
        return ConfigurationResult<ConfigurationRecoveryReport>::Failure(
            ConfigurationErrorCode::Corrupt,
            "Both configuration candidates were rejected; primary: " +
                primary.Error().message + "; backup: " + backup.Error().message,
            path_);
    }

    ConfigurationResult<void> Save(const ConfigurationSnapshot& snapshot) override {
        std::lock_guard<std::mutex> saveLock(gFileSaveMutex);
        auto preparedDirectory = Platform::PreparePrivateDirectory(std::filesystem::path(path_).parent_path());
        if (!preparedDirectory) return preparedDirectory;
        std::string permissionError;
        const auto backupPath = path_ + ".bak";
        if (!EnsurePrivateStorageDirectory(std::filesystem::path(path_).parent_path(), permissionError) ||
            !RejectUnsafeExistingConfigurationFile(path_, permissionError) ||
            !RejectUnsafeExistingConfigurationFile(backupPath, permissionError)) {
            return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security, permissionError, path_);
        }
        CrossProcessFileLock processLock(path_ + ".lock");
        if (!processLock.Acquired()) {
            return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Io, "Cannot acquire cross-process configuration lock", path_ + ".lock");
        }

        auto primary = ReadOne(path_);
        auto backup = ReadOne(backupPath);
        const bool primaryIsValid = static_cast<bool>(primary);
        std::string currentPath;
        ConfigurationResult<ConfigurationSnapshot> current =
            ConfigurationResult<ConfigurationSnapshot>::Failure(
                ConfigurationErrorCode::NotFound, "No valid persisted snapshot", path_);
        if (primary && backup) {
            if (backup.Value().revision > primary.Value().revision) {
                current = backup;
                currentPath = backupPath;
            } else {
                current = primary;
                currentPath = path_;
            }
        } else if (primary) {
            current = primary;
            currentPath = path_;
        } else if (backup) {
            current = backup;
            currentPath = backupPath;
        }
        if (snapshot.format_version == 0) {
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::InvalidArgument, "Snapshot format version must be positive", path_);
        }
        if (current) {
            if (snapshot.revision < current.Value().revision) {
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::Conflict, "Refusing to overwrite a newer persisted snapshot", path_);
            }
            if (snapshot.revision == current.Value().revision) {
                if (snapshot.values != current.Value().values ||
                    snapshot.format_version != current.Value().format_version ||
                    snapshot.active_profile != current.Value().active_profile ||
                    snapshot.value_sources != current.Value().value_sources ||
                    snapshot.secret_keys != current.Value().secret_keys) {
                    return ConfigurationResult<void>::Failure(
                        ConfigurationErrorCode::Conflict, "Snapshot revision is already used by different persisted data", path_);
                }
                // A matching backup is not enough to declare success: when the primary
                // was missing or corrupt, continue through the atomic replacement below
                // to heal it from the already validated snapshot.
                if (primaryIsValid && primary.Value().revision == snapshot.revision)
                    return ConfigurationResult<void>::Success();
            }
        }

        ConfigurationSerializer serializer;
        ConfigurationValue::Object persistedValues = snapshot.values;
        struct PersistedValuesWiper {
            ConfigurationValue::Object& values;
            ~PersistedValuesWiper() {
                for (auto& entry : values)
                    ConfigurationSecretValue::SecureErase(entry.second);
            }
        } persistedValuesWiper{persistedValues};
        if (!snapshot.secret_keys.empty() && !secretProtector_) {
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Security, "Secret protector is unavailable; refusing plaintext persistence", path_);
        }
        for (const auto& key : snapshot.secret_keys) {
            const auto found = persistedValues.find(key);
            if (found == persistedValues.end()) {
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::InvalidArgument, "Secret metadata references a missing value", key);
            }
            ConfigurationValue::Object singleValue;
            struct SingleValueWiper {
                ConfigurationValue::Object& values;
                ~SingleValueWiper() {
                    for (auto& entry : values)
                        ConfigurationSecretValue::SecureErase(entry.second);
                }
            } singleValueWiper{singleValue};
            singleValue.emplace("key", ConfigurationValue(key));
            singleValue.emplace("value", found->second);
            auto plaintext = serializer.Serialize(singleValue);
            if (!plaintext) return plaintext.Error();
            struct PlaintextWiper {
                std::string& value;
                ~PlaintextWiper() {
                    volatile char* bytes = value.empty() ? nullptr : value.data();
                    for (std::size_t i = 0; i < value.size(); ++i) bytes[i] = '\0';
                }
            } wipe{plaintext.Value()};
            auto protectedValue = secretProtector_->Protect(plaintext.Value());
            if (!protectedValue) return protectedValue.Error();
            ConfigurationSecretValue::SecureErase(found->second);
            persistedValues.insert_or_assign(key, ConfigurationValue(std::move(protectedValue.Value())));
        }
        ConfigurationValue::Object metadataValues;
        if (!snapshot.active_profile.empty())
            metadataValues.emplace("active_profile", ConfigurationValue(snapshot.active_profile));
        for (const auto& [key, source] : snapshot.value_sources)
            metadataValues.emplace("source:" + key, ConfigurationValue(source));
        for (const auto& key : snapshot.secret_keys)
            metadataValues.emplace("secret:" + key, ConfigurationValue("1"));
        auto encodedMetadata = serializer.Serialize(metadataValues);
        if (!encodedMetadata) return encodedMetadata.Error();
        auto encoded = serializer.Serialize(persistedValues);
        if (!encoded) return encoded.Error();
        std::string data(kSnapshotHeaderV3);
        data += std::to_string(snapshot.revision);
        data.push_back('\n');
        data += std::to_string(snapshot.format_version);
        data.push_back('\n');
        data += std::to_string(encodedMetadata.Value().size());
        data.push_back('\n');
        data += encodedMetadata.Value();
        data += encoded.Value();
        data += "\nGPCS3-INTEGRITY-SHA256-V1=" + Integrity::Sha256Hex(data);
        if(authenticator_) {
            auto tag=authenticator_->Sign(3,path_,data);
            if(!tag)return tag.Error();
            data += "\nGPCS3-AUTH-HMAC-SHA256-V1=" + tag.Value();
        }
        if (data.size() > kMaximumConfigurationFileBytes) {
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::InvalidArgument, "Serialized snapshot exceeds the 16 MiB limit", path_);
        }

        const auto temporaryPath = UniqueSiblingPath(path_, "tmp");
        const auto backupTemporaryPath = UniqueSiblingPath(path_, "bak.tmp");
        struct TemporaryPathCleanup {
            std::string path;
            ~TemporaryPathCleanup() { std::error_code ignored; std::filesystem::remove(path, ignored); }
        } temporaryCleanup{temporaryPath}, backupTemporaryCleanup{backupTemporaryPath};
        if (!WritePrivateConfigurationFile(temporaryPath, data, permissionError)) {
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Security, permissionError, temporaryPath);
        }
        auto temporaryCreated = Checkpoint(ConfigurationSaveStage::TemporaryCreated);
        if (!temporaryCreated) {
            std::error_code ignored;
            std::filesystem::remove(temporaryPath, ignored);
            return temporaryCreated;
        }

        auto injected = Checkpoint(ConfigurationSaveStage::TemporaryWritten);
        if (!injected) return injected;
        std::string flushError;
        if (!FlushFileToStorage(temporaryPath, flushError)) {
            std::error_code ignored;
            std::filesystem::remove(temporaryPath, ignored);
            return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Io, flushError, temporaryPath);
        }

        injected = Checkpoint(ConfigurationSaveStage::TemporaryFlushed);
        if (!injected) return injected;
        // Preserve the last committed primary as a recoverable backup before replacement.
        if (current && !currentPath.empty()) {
            std::ifstream previousFile(currentPath, std::ios::binary);
            std::string previousBytes((std::istreambuf_iterator<char>(previousFile)),
                                      std::istreambuf_iterator<char>());
            if (previousFile.bad()) {
                std::error_code ignored;
                std::filesystem::remove(temporaryPath, ignored);
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::Io, "Cannot read highest-revision configuration candidate for backup", currentPath);
            }
            if (!WritePrivateConfigurationFile(backupTemporaryPath, previousBytes, permissionError)) {
                std::error_code ignored;
                std::filesystem::remove(temporaryPath, ignored);
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::Security, "Cannot stage private configuration backup: " + permissionError, backupTemporaryPath);
            }
            injected = Checkpoint(ConfigurationSaveStage::BackupCopied);
            if (!injected) return injected;
            if (!FlushFileToStorage(backupTemporaryPath, flushError)) {
                std::error_code ignored;
                std::filesystem::remove(temporaryPath, ignored);
                std::filesystem::remove(backupTemporaryPath, ignored);
                return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Io, flushError, backupTemporaryPath);
            }
            injected = Checkpoint(ConfigurationSaveStage::BackupFlushed);
            if (!injected) return injected;
#if defined(_WIN32)
            if (!::MoveFileExW(std::filesystem::path(backupTemporaryPath).c_str(),
                               std::filesystem::path(backupPath).c_str(),
                               MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                const auto error = ::GetLastError();
                std::error_code ignored;
                std::filesystem::remove(temporaryPath, ignored);
                std::filesystem::remove(backupTemporaryPath, ignored);
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::Io,
                    "Cannot publish configuration backup; Win32 error " + std::to_string(error), backupPath);
            }
#else
            std::error_code backupRenameError;
            std::filesystem::rename(backupTemporaryPath, backupPath, backupRenameError);
            if (backupRenameError) {
                std::error_code ignored;
                std::filesystem::remove(temporaryPath, ignored);
                std::filesystem::remove(backupTemporaryPath, ignored);
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::Io, "Cannot publish configuration backup: " + backupRenameError.message(), backupPath);
            }
#endif
            if (!ValidatePrivateConfigurationFile(backupPath, permissionError)) {
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::Security, "Published backup failed permission verification: " + permissionError,
                    backupPath);
            }
            injected = Checkpoint(ConfigurationSaveStage::BackupPublished);
            if (!injected) return injected;
            if (!FlushDirectory(std::filesystem::path(path_).parent_path(), flushError)) {
                std::error_code ignored;
                std::filesystem::remove(temporaryPath, ignored);
                return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Io, flushError, std::filesystem::path(path_).parent_path().string());
            }
            injected = Checkpoint(ConfigurationSaveStage::BackupDirectoryFlushed);
            if (!injected) return injected;
        }

#if defined(_WIN32)
        const std::filesystem::path temporaryFile(temporaryPath);
        const std::filesystem::path destinationFile(path_);
        if (!::MoveFileExW(temporaryFile.c_str(), destinationFile.c_str(),
                           MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            const auto error = ::GetLastError();
            std::error_code ignored;
            std::filesystem::remove(temporaryPath, ignored);
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Io,
                "Atomic configuration replacement failed with Win32 error " + std::to_string(error), path_);
        }
#else
        std::error_code renameError;
        std::filesystem::rename(temporaryPath, path_, renameError);
        if (renameError) {
            std::error_code ignored;
            std::filesystem::remove(temporaryPath, ignored);
            return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Io, renameError.message(), path_);
        }
#endif
        if (!ValidatePrivateConfigurationFile(path_, permissionError)) {
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Security, "Published configuration failed permission verification: " + permissionError,
                path_);
        }
        injected = Checkpoint(ConfigurationSaveStage::PrimaryReplaced);
        if (!injected) return injected;
        const auto parent = std::filesystem::path(path_).parent_path();
        if (!FlushDirectory(parent, flushError)) {
            return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Io, flushError, parent.string());
        }
        injected = Checkpoint(ConfigurationSaveStage::PrimaryDirectoryFlushed);
        if (!injected) return injected;
        return ConfigurationResult<void>::Success();
    }
};
} // namespace

std::shared_ptr<ConfigurationStore> CreateFileConfigurationStore(
    std::string path, ConfigurationSaveFaultInjector faultInjector,
    std::shared_ptr<ConfigurationSecretProtector> secretProtector,
    std::shared_ptr<ConfigurationAuthenticator> authenticator) {
    const bool authenticated = authenticator && authenticator->IsInitialized();
    auto store = std::make_shared<FileStore>(std::move(path), std::move(faultInjector),
        std::move(secretProtector), std::move(authenticator), nullptr);
    if (authenticated) {
        auto token = std::shared_ptr<const AuthenticatedStoreToken>(
            new AuthenticatedStoreToken(std::weak_ptr<const ConfigurationStore>(store)));
        store->AttachAuthenticatedToken(std::move(token));
    }
    return store;
}
bool IsTrustedAuthenticatedConfigurationStore(const ConfigurationStore* store) noexcept {
    const auto* capability = dynamic_cast<const AuthenticatedConfigurationStoreCapability*>(store);
    if (!capability || !store) return false;
    const auto token = capability->AuthenticatedToken();
    if (!token) return false;
    const auto owner = token->owner_.lock();
    return owner && owner.get() == store;
}

} // namespace GPlatform::Configuration
