#include "GPlatform/Configuration/Configuration.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

#if defined(_WIN32)
#include <windows.h>
#include <aclapi.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

static_assert(!std::is_copy_constructible_v<GPlatform::Configuration::ConfigurationSecretValue>,
              "Authorized secret values must not be copyable");

using namespace GPlatform::Configuration;

namespace {
void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

class TestSecretProtector final : public ConfigurationSecretProtector {
public:
    bool failUnprotect{false};
    bool failProtect{false};

    ConfigurationResult<std::string> Protect(const std::string& plaintext) override {
        if (failProtect) return ConfigurationResult<std::string>::Failure(
            ConfigurationErrorCode::Security, "Test protector rejected the write");
        std::string encoded = "test-protector:v1:";
        static constexpr char digits[] = "0123456789abcdef";
        for (const unsigned char byte : plaintext) {
            const unsigned char value = static_cast<unsigned char>(byte ^ 0x5a);
            encoded.push_back(digits[value >> 4]);
            encoded.push_back(digits[value & 0x0f]);
        }
        return encoded;
    }

    ConfigurationResult<std::string> Unprotect(const std::string& envelope) override {
        if (failUnprotect || envelope.rfind("test-protector:v1:", 0) != 0)
            return ConfigurationResult<std::string>::Failure(
                ConfigurationErrorCode::Security, "Test protector rejected the envelope");
        const auto hex = envelope.substr(std::string("test-protector:v1:").size());
        if (hex.empty() || hex.size() % 2 != 0)
            return ConfigurationResult<std::string>::Failure(
                ConfigurationErrorCode::Corrupt, "Malformed test envelope");
        auto digit = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        };
        std::string plaintext;
        for (std::size_t i = 0; i < hex.size(); i += 2) {
            const int high = digit(hex[i]);
            const int low = digit(hex[i + 1]);
            if (high < 0 || low < 0)
                return ConfigurationResult<std::string>::Failure(
                    ConfigurationErrorCode::Corrupt, "Malformed test envelope");
            plaintext.push_back(static_cast<char>(((high << 4) | low) ^ 0x5a));
        }
        return plaintext;
    }
};

ConfigurationRule SecretRule(const ConfigurationPath& path) {
    ConfigurationRule rule;
    rule.path = path;
    rule.expected_type = "string";
    rule.sensitivity = ConfigurationSensitivity::Sensitive;
    return rule;
}
}

#if defined(_WIN32)
namespace {
void TestWindowsNativeSecretProtectorRoundTrip() {
    auto protector = CreatePlatformSecretProtector();
    const std::string secret = "windows-native-dpapi-secret-5c31";
    const auto protectedValue = protector->Protect(secret);
    Require(static_cast<bool>(protectedValue), "Windows DPAPI protection failed");
    Require(protectedValue.Value().find(secret) == std::string::npos,
            "Windows DPAPI envelope contains plaintext");
    Require(protectedValue.Value().rfind("gpcs-secret:v1:windows-dpapi:", 0) == 0,
            "Windows DPAPI envelope metadata is missing");
    const auto restored = protector->Unprotect(protectedValue.Value());
    Require(restored && restored.Value() == secret,
            "Windows DPAPI native round-trip failed");
    const std::string currentPrefix = "gpcs-secret:v1:windows-dpapi:";
    const std::string legacyEnvelope = "dpapi:v1:" +
        protectedValue.Value().substr(currentPrefix.size());
    const auto restoredLegacy = protector->Unprotect(legacyEnvelope);
    Require(restoredLegacy && restoredLegacy.Value() == secret,
            "Legacy Windows DPAPI envelope migration compatibility failed");
}
}
#endif

int main() {
    try {
#if defined(_WIN32)
        TestWindowsNativeSecretProtectorRoundTrip();
#endif
        const auto path = ConfigurationPath::Parse("service.access_token");
        Require(static_cast<bool>(path), "secret path did not parse");
        const auto testDirectory = std::filesystem::temp_directory_path() /
                                   "gplatform_configuration_secret_storage_test";
        std::error_code ignored;
        std::filesystem::remove_all(testDirectory, ignored);
        Require(!ignored, "could not clear isolated configuration test directory");
        const auto file = testDirectory / "settings.gpc";

        auto protector = std::make_shared<TestSecretProtector>();
        auto store = CreateFileConfigurationStore(file.string(), {}, protector);
        ConfigurationService service(store);
        Require(static_cast<bool>(service.Define(SecretRule(path.Value()))),
                "sensitive schema rule could not be defined");
        service.SetSecretAuthorizer([](const std::string& principal, const ConfigurationPath&,
                                       ConfigurationSecretOperation operation) {
            return principal == "security-admin" &&
                   (operation == ConfigurationSecretOperation::Read ||
                    operation == ConfigurationSecretOperation::Write);
        });

        const std::string secret = "sensitive-test-value-9b4d";
        bool eventWasRedacted = false;
        service.Watcher().Subscribe([&](const ConfigurationChangedEvent& event) {
            eventWasRedacted = event.new_value.ToString() == "[REDACTED]" &&
                               event.old_value.ToString() == "[REDACTED]";
        });

        Require(!service.Set(path.Value(), ConfigurationValue(secret)),
                "ordinary Set accepted a sensitive value");
        Require(static_cast<bool>(service.SetSecret(path.Value(), ConfigurationValue(secret), "security-admin")),
                "authorized secret write failed");
        Require(eventWasRedacted, "secret change event exposed a plaintext value");

        const auto publicValue = service.Get(path.Value());
        Require(publicValue && publicValue->ToString() == "[REDACTED]",
                "ordinary Get exposed a secret");
        Require(!service.GetSecret(path.Value(), "untrusted"),
                "unauthorized secret read was accepted");
        auto authorizedValue = service.GetSecret(path.Value(), "security-admin");
        Require(authorizedValue && authorizedValue.Value().ToString() == "[REDACTED]" &&
                    authorizedValue.Value().Reveal().ToString() == secret,
                "authorized secret read did not return the original value");
        ConfigurationSecretValue movedSecret(std::move(authorizedValue.Value()));
        Require(authorizedValue.Value().Reveal().IsNull() &&
                    movedSecret.Reveal().ToString() == secret,
                "moving a secret wrapper did not clear the moved-from owner");
        ConfigurationValue nestedTemporary(ConfigurationValue::Object{
            {"credential", ConfigurationValue(secret)},
            {"items", ConfigurationValue::Array{ConfigurationValue(secret)}}});
        ConfigurationSecretValue::SecureErase(nestedTemporary);
        Require(nestedTemporary.IsNull(),
                "secure erase did not clear nested temporary configuration values");
        Require(service.Snapshot().values.at("service.access_token").ToString() == "[REDACTED]",
                "public snapshot exposed a secret");

#if !defined(_WIN32)
        const mode_t previousUmask = ::umask(0777);
        const auto initialSave = service.Save();
        ::umask(previousUmask);
        Require(static_cast<bool>(initialSave), "secret snapshot save failed");
#else
        Require(static_cast<bool>(service.Save()), "secret snapshot save failed");
#endif
#if defined(_WIN32)
        auto verifyPrivateAcl = [](const std::filesystem::path& target) {
            PACL acl = nullptr;
            PSECURITY_DESCRIPTOR descriptor = nullptr;
            const DWORD result = ::GetNamedSecurityInfoW(
                const_cast<LPWSTR>(target.c_str()), SE_FILE_OBJECT,
                DACL_SECURITY_INFORMATION, nullptr, nullptr, &acl, nullptr, &descriptor);
            ACL_SIZE_INFORMATION info{};
            const bool valid = result == ERROR_SUCCESS && acl &&
                ::GetAclInformation(acl, &info, sizeof(info), AclSizeInformation) &&
                info.AceCount == 1;
            if (descriptor) ::LocalFree(descriptor);
            return valid;
        };
        Require(verifyPrivateAcl(file), "primary configuration file ACL is not owner-only");
        Require(verifyPrivateAcl(testDirectory), "configuration directory ACL is not owner-only");
#else
        struct stat fileInfo{}, directoryInfo{};
        Require(::stat(file.c_str(), &fileInfo) == 0 &&
                    (fileInfo.st_mode & 0777) == 0600 &&
                    fileInfo.st_uid == ::geteuid() && fileInfo.st_nlink == 1,
                "primary configuration file permissions are not owner-only");
        Require(::stat(testDirectory.c_str(), &directoryInfo) == 0 &&
                    (directoryInfo.st_mode & 0777) == 0700 &&
                    directoryInfo.st_uid == ::geteuid(),
                "configuration directory permissions are not owner-only");
#endif
        std::ifstream input(file, std::ios::binary);
        const std::string persisted((std::istreambuf_iterator<char>(input)),
                                    std::istreambuf_iterator<char>());
        Require(persisted.find(secret) == std::string::npos,
                "plaintext secret was persisted to the primary file");
        Require(persisted.find("secret:service.access_token") != std::string::npos,
                "explicit secret metadata was not persisted");
        Require(persisted.find("test-protector:v1:") != std::string::npos,
                "protected secret envelope was not persisted");

        const std::string rotatedSecret = secret + "-rotated";
        Require(static_cast<bool>(service.SetSecret(
                    path.Value(), ConfigurationValue(rotatedSecret), "security-admin")),
                "second authorized secret write failed");
        Require(static_cast<bool>(service.Save()), "second secret snapshot save failed");
        const auto readFile = [](const std::filesystem::path& filePath) {
            std::ifstream stream(filePath, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(stream)),
                               std::istreambuf_iterator<char>());
        };
        const std::string primaryAfterUpdate = readFile(file);
        const std::string backupAfterUpdate = readFile(file.string() + ".bak");
        Require(primaryAfterUpdate.find(secret) == std::string::npos &&
                    primaryAfterUpdate.find(rotatedSecret) == std::string::npos,
                "primary snapshot exposed a secret after replacement");
        Require(backupAfterUpdate.find(secret) == std::string::npos &&
                    backupAfterUpdate.find(rotatedSecret) == std::string::npos,
                "backup snapshot exposed a secret after replacement");
#if defined(_WIN32)
        Require(verifyPrivateAcl(file) && verifyPrivateAcl(file.string() + ".bak"),
                "primary or backup ACL was not preserved across replacement");
#else
        struct stat primaryInfo{}, backupInfo{};
        Require(::stat(file.c_str(), &primaryInfo) == 0 &&
                    ::stat((file.string() + ".bak").c_str(), &backupInfo) == 0 &&
                    (primaryInfo.st_mode & 0777) == 0600 &&
                    (backupInfo.st_mode & 0777) == 0600 &&
                    primaryInfo.st_uid == ::geteuid() && backupInfo.st_uid == ::geteuid() &&
                    primaryInfo.st_nlink == 1 && backupInfo.st_nlink == 1,
                "primary or backup permissions were not preserved across replacement");
#endif

        ConfigurationService restored(CreateFileConfigurationStore(file.string(), {}, protector));
        Require(static_cast<bool>(restored.Define(SecretRule(path.Value()))),
                "restored schema rule could not be defined");
        restored.SetSecretAuthorizer([](const std::string& principal, const ConfigurationPath&,
                                        ConfigurationSecretOperation) {
            return principal == "security-admin";
        });
#if !defined(_WIN32)
        Require(::chmod(file.c_str(), 0644) == 0 &&
                    ::chmod(testDirectory.c_str(), 0755) == 0,
                "could not create permissive legacy permission fixture");
#endif
        Require(static_cast<bool>(restored.Load()), "encrypted secret snapshot did not load");
#if !defined(_WIN32)
        struct stat repairedFileInfo{}, repairedDirectoryInfo{};
        Require(::stat(file.c_str(), &repairedFileInfo) == 0 &&
                    ::stat(testDirectory.c_str(), &repairedDirectoryInfo) == 0 &&
                    (repairedFileInfo.st_mode & 0777) == 0600 &&
                    (repairedDirectoryInfo.st_mode & 0777) == 0700,
                "loading did not repair existing configuration permissions");
#endif
        {
            const auto restoredSecret = restored.GetSecret(path.Value(), "security-admin");
            Require(restoredSecret && restoredSecret.Value().ToString() == "[REDACTED]" &&
                           restoredSecret.Value().Reveal().ToString() == rotatedSecret,
                    "encrypted secret did not round-trip");
        }

        Require(!restored.EraseSecret(path.Value(), "untrusted"),
                "unauthorized legacy secret deletion was accepted");
        Require(static_cast<bool>(restored.EraseSecret(path.Value(), "security-admin")),
                "authorized legacy secret deletion failed");
        Require(!restored.GetSecret(path.Value(), "security-admin"),
                "deleted secret remained readable");

#if !defined(_WIN32)
        const auto symlinkTarget = testDirectory / "symlink-target.gpc";
        const auto symlinkPath = testDirectory / "symlink-settings.gpc";
        {
            std::ofstream targetOutput(symlinkTarget, std::ios::binary);
            targetOutput << "must-not-be-followed";
        }
        std::filesystem::create_symlink(symlinkTarget, symlinkPath, ignored);
        Require(!ignored, "could not create symbolic-link security fixture");
        const auto linkedDirectory = std::filesystem::temp_directory_path() /
                                     "gplatform_configuration_secret_storage_link";
        std::filesystem::remove(linkedDirectory, ignored);
        std::filesystem::create_directory_symlink(testDirectory, linkedDirectory, ignored);
        Require(!ignored, "could not create symbolic-link directory fixture");
        const auto throughDirectoryLink = linkedDirectory / "outside.gpc";
        auto directoryLinkStore = CreateFileConfigurationStore(throughDirectoryLink.string(), {}, protector);
        Require(!directoryLinkStore->Save(ConfigurationSnapshot{}),
                "file store accepted a symbolic-link storage directory");
        std::filesystem::remove(linkedDirectory, ignored);
        auto symlinkStore = CreateFileConfigurationStore(symlinkPath.string(), {}, protector);
        ConfigurationSnapshot symlinkSnapshot;
        symlinkSnapshot.revision = 1;
        Require(!symlinkStore->Save(symlinkSnapshot),
                "file store accepted a symbolic-link destination");
        std::ifstream targetInput(symlinkTarget, std::ios::binary);
        const std::string targetContents((std::istreambuf_iterator<char>(targetInput)),
                                         std::istreambuf_iterator<char>());
        Require(targetContents == "must-not-be-followed",
                "symbolic-link rejection modified the link target");
#endif

        auto rejectingProtector = std::make_shared<TestSecretProtector>();
        rejectingProtector->failUnprotect = true;
        auto rejectingStore = CreateFileConfigurationStore(file.string(), {}, rejectingProtector);
        Require(!rejectingStore->Load(),
                "store exposed a secret after native unprotection failed");

        auto failingWriter = std::make_shared<TestSecretProtector>();
        failingWriter->failProtect = true;
        const auto failedWriteFile = file.string() + ".failed-write";
        auto failingStore = CreateFileConfigurationStore(failedWriteFile, {}, failingWriter);
        ConfigurationSnapshot rejectedSnapshot;
        rejectedSnapshot.revision = 1;
        rejectedSnapshot.values.emplace(path.Value().ToString(), ConfigurationValue(secret));
        rejectedSnapshot.secret_keys.push_back(path.Value().ToString());
        Require(!failingStore->Save(rejectedSnapshot),
                "store accepted a secret when protection failed");
        Require(!std::filesystem::exists(failedWriteFile),
                "failed protection created a plaintext persistence file");

        std::filesystem::remove_all(testDirectory, ignored);
        return 0;
    } catch (const std::exception&) {
        return 1;
    }
}
