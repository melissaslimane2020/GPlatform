#include "GPlatform/Configuration/Configuration.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

#if defined(_WIN32)
#include <windows.h>
#include <aclapi.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {
void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::string Checksum(const std::string& bytes) {
    std::uint64_t hash = 14695981039346656037ull;
    for (const unsigned char byte : bytes) {
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    constexpr char digits[] = "0123456789abcdef";
    std::string result(16, '0');
    for (int i = 15; i >= 0; --i) {
        result[static_cast<std::size_t>(i)] = digits[hash & 0x0f];
        hash >>= 4;
    }
    return result;
}

void Write(const std::filesystem::path& path, const std::string& data) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    Require(static_cast<bool>(output), "could not create legacy fixture");
    output.write(data.data(), static_cast<std::streamsize>(data.size()));
    Require(static_cast<bool>(output), "could not write legacy fixture");
}

std::string Read(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void VerifyMigrated(const std::filesystem::path& path, const std::string& legacyData) {
    Write(path, legacyData);
    auto store = GPlatform::Configuration::CreateFileConfigurationStore(path.string());
    GPlatform::Configuration::ConfigurationService service(store);
    const auto loaded = service.Load();
    Require(static_cast<bool>(loaded), "modern service failed to import legacy configuration");

    const auto snapshot = service.Snapshot();
    const auto found = snapshot.values.find("renderer.backend");
    Require(found != snapshot.values.end(), "legacy setting was lost during import");
    const auto* value = std::get_if<std::string>(&found->second.Data());
    Require(value && *value == "vulkan", "legacy setting value changed during import");
    Require(snapshot.format_version == 1, "legacy snapshot was not assigned the current format version");

    const auto persisted = Read(path);
    Require(persisted.rfind("GPCS3\n", 0) == 0,
            "legacy configuration was not rewritten using the modern atomic format");
#if defined(_WIN32)
    PACL fileAcl = nullptr, directoryAcl = nullptr;
    PSECURITY_DESCRIPTOR fileDescriptor = nullptr, directoryDescriptor = nullptr;
    const DWORD fileAclResult = ::GetNamedSecurityInfoW(
        const_cast<LPWSTR>(path.c_str()), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
        nullptr, nullptr, &fileAcl, nullptr, &fileDescriptor);
    const DWORD directoryAclResult = ::GetNamedSecurityInfoW(
        const_cast<LPWSTR>(path.parent_path().c_str()), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
        nullptr, nullptr, &directoryAcl, nullptr, &directoryDescriptor);
    ACL_SIZE_INFORMATION fileAclInfo{}, directoryAclInfo{};
    const bool privateAcls = fileAclResult == ERROR_SUCCESS && directoryAclResult == ERROR_SUCCESS &&
        fileAcl && directoryAcl &&
        ::GetAclInformation(fileAcl, &fileAclInfo, sizeof(fileAclInfo), AclSizeInformation) &&
        ::GetAclInformation(directoryAcl, &directoryAclInfo, sizeof(directoryAclInfo), AclSizeInformation) &&
        fileAclInfo.AceCount == 1 && directoryAclInfo.AceCount == 1;
    if (fileDescriptor) ::LocalFree(fileDescriptor);
    if (directoryDescriptor) ::LocalFree(directoryDescriptor);
    Require(privateAcls, "legacy migration did not preserve owner-only Windows ACLs");
#else
    struct stat migratedFileInfo{}, migratedDirectoryInfo{};
    Require(::stat(path.c_str(), &migratedFileInfo) == 0 &&
                ::stat(path.parent_path().c_str(), &migratedDirectoryInfo) == 0 &&
                (migratedFileInfo.st_mode & 0777) == 0600 &&
                (migratedDirectoryInfo.st_mode & 0777) == 0700 &&
                migratedFileInfo.st_uid == ::geteuid() &&
                migratedDirectoryInfo.st_uid == ::geteuid(),
            "legacy migration did not preserve owner-only POSIX permissions");
#endif
    const auto reloaded = store->Load();
    Require(static_cast<bool>(reloaded), "modern store could not read its migrated snapshot");
    Require(reloaded.Value().values == snapshot.values, "migrated snapshot did not round-trip");
}
}

int main() {
    const auto root = std::filesystem::temp_directory_path() /
        ("gplatform-legacy-format-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        std::filesystem::create_directories(root);

        const std::string plain =
            "# Existing GPlatform configuration\n"
            "renderer.backend = vulkan\n"
            "audio.volume = 0.75\n";
        VerifyMigrated(root / "plain.cfg", plain);

        const std::string atomicPayload =
            "renderer.backend = vulkan\n"
            "audio.volume = 0.75\n";
        VerifyMigrated(root / "atomic.cfg",
            "# GPLATFORM_ATOMIC_V1 checksum=" + Checksum(atomicPayload) + "\n" + atomicPayload);

        const auto secretPath = root / "unprotected-secret.cfg";
        Write(secretPath, "auth.password = plaintext\n");
        GPlatform::Configuration::ConfigurationService secretService(
            GPlatform::Configuration::CreateFileConfigurationStore(secretPath.string()));
        const auto rejectedSecret = secretService.Load();
        Require(!rejectedSecret, "legacy plaintext secret was imported into the generic store");
        Require(rejectedSecret.Error().code == GPlatform::Configuration::ConfigurationErrorCode::Security,
                "legacy plaintext secret did not fail with a security error");

        const auto typedSecretPath = root / "typed-unprotected-secret.cfg";
        Write(typedSecretPath,
            "# GPlatform Configuration v1\n"
            "auth.password=s:plaintext\n");
        GPlatform::Configuration::ConfigurationService typedSecretService(
            GPlatform::Configuration::CreateFileConfigurationStore(typedSecretPath.string()));
        const auto rejectedTypedSecret = typedSecretService.Load();
        Require(!rejectedTypedSecret, "typed legacy plaintext secret was imported");
        Require(rejectedTypedSecret.Error().code == GPlatform::Configuration::ConfigurationErrorCode::Security,
                "typed legacy plaintext secret did not fail with a security error");

        const auto corruptPath = root / "corrupt-atomic.cfg";
        Write(corruptPath, "# GPLATFORM_ATOMIC_V1 checksum=0000000000000000\n" + atomicPayload);
        GPlatform::Configuration::ConfigurationService corruptService(
            GPlatform::Configuration::CreateFileConfigurationStore(corruptPath.string()));
        Require(!corruptService.Load(), "legacy atomic file with an invalid checksum was accepted");

        std::filesystem::remove_all(root);
        std::cout << "Legacy configuration migration tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
        return 1;
    }
}
