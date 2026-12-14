#include "GPlatform/Core/ConfigurationSecurity.hpp"

#include <Windows.h>
#include <Aclapi.h>
#include <Wincrypt.h>

#include <array>
#include <cctype>
#include <limits>
#include <vector>

namespace GPlatform::Core
{
    namespace
    {
        void SetError(std::string* error, const char* message)
        {
            if (error) *error = message;
        }

        std::string HexEncode(const BYTE* bytes, DWORD size)
        {
            constexpr char digits[] = "0123456789abcdef";
            std::string result;
            result.reserve(static_cast<std::size_t>(size) * 2);
            for (DWORD i = 0; i < size; ++i)
            {
                result.push_back(digits[bytes[i] >> 4]);
                result.push_back(digits[bytes[i] & 0x0f]);
            }
            return result;
        }

        bool HexDecode(std::string_view text, std::vector<BYTE>& bytes)
        {
            if (text.empty() || text.size() % 2 != 0) return false;
            const auto nibble = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                return -1;
            };
            bytes.clear();
            bytes.reserve(text.size() / 2);
            for (std::size_t i = 0; i < text.size(); i += 2)
            {
                const int high = nibble(text[i]);
                const int low = nibble(text[i + 1]);
                if (high < 0 || low < 0) return false;
                bytes.push_back(static_cast<BYTE>((high << 4) | low));
            }
            return true;
        }

        bool GetCurrentUserSid(std::vector<BYTE>& storage, PSID& sid)
        {
            HANDLE token = nullptr;
            if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
            DWORD required = 0;
            (void)GetTokenInformation(token, TokenUser, nullptr, 0, &required);
            if (required == 0)
            {
                CloseHandle(token);
                return false;
            }
            storage.resize(required);
            const bool queried = GetTokenInformation(token, TokenUser, storage.data(), required, &required) != FALSE;
            CloseHandle(token);
            if (!queried) return false;
            sid = reinterpret_cast<TOKEN_USER*>(storage.data())->User.Sid;
            return IsValidSid(sid) != FALSE;
        }
    }

    bool ConfigurationSecurity::ApplyPrivateFilePermissions(
        const std::filesystem::path& path, std::string* error)
    {
        if (path.empty() || GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES)
        {
            SetError(error, "Configuration file does not exist; permissions were not changed.");
            return false;
        }

        std::vector<BYTE> sidStorage;
        PSID userSid = nullptr;
        if (!GetCurrentUserSid(sidStorage, userSid))
        {
            SetError(error, "The current Windows user SID could not be resolved.");
            return false;
        }

        std::array<BYTE, SECURITY_MAX_SID_SIZE> systemStorage{};
        DWORD systemSize = static_cast<DWORD>(systemStorage.size());
        if (!CreateWellKnownSid(WinLocalSystemSid, nullptr, systemStorage.data(), &systemSize))
        {
            SetError(error, "Windows SYSTEM security identity could not be created.");
            return false;
        }
        std::array<BYTE, SECURITY_MAX_SID_SIZE> adminsStorage{};
        DWORD adminsSize = static_cast<DWORD>(adminsStorage.size());
        if (!CreateWellKnownSid(WinBuiltinAdministratorsSid, nullptr, adminsStorage.data(), &adminsSize))
        {
            SetError(error, "Windows Administrators security identity could not be created.");
            return false;
        }

        EXPLICIT_ACCESSW entries[3]{};
        const auto configure = [](EXPLICIT_ACCESSW& entry, PSID sid, TRUSTEE_TYPE type) {
            entry.grfAccessPermissions = GENERIC_ALL;
            entry.grfAccessMode = SET_ACCESS;
            entry.grfInheritance = NO_INHERITANCE;
            entry.Trustee.TrusteeForm = TRUSTEE_IS_SID;
            entry.Trustee.TrusteeType = type;
            entry.Trustee.ptstrName = static_cast<LPWSTR>(sid);
        };
        configure(entries[0], userSid, TRUSTEE_IS_USER);
        configure(entries[1], systemStorage.data(), TRUSTEE_IS_USER);
        configure(entries[2], adminsStorage.data(), TRUSTEE_IS_WELL_KNOWN_GROUP);

        PACL acl = nullptr;
        const DWORD aclResult = SetEntriesInAclW(3, entries, nullptr, &acl);
        if (aclResult != ERROR_SUCCESS)
        {
            SetError(error, "A private configuration access-control list could not be created.");
            return false;
        }
        const DWORD result = SetNamedSecurityInfoW(
            const_cast<LPWSTR>(path.c_str()), SE_FILE_OBJECT,
            DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
            nullptr, nullptr, acl, nullptr);
        LocalFree(acl);
        if (result != ERROR_SUCCESS)
        {
            SetError(error, "Windows rejected the private configuration file permissions.");
            return false;
        }
        if (error) error->clear();
        return true;
    }

    bool ConfigurationSecurity::ProtectSecret(
        std::string_view plaintext, std::string& protectedValue, std::string* error)
    {
        if (plaintext.size() > static_cast<std::size_t>((std::numeric_limits<DWORD>::max)()))
        {
            SetError(error, "Configuration secret exceeds the Windows DPAPI size limit.");
            return false;
        }
        BYTE emptyInput = 0;
        DATA_BLOB input{static_cast<DWORD>(plaintext.size()),
            plaintext.empty() ? &emptyInput : reinterpret_cast<BYTE*>(const_cast<char*>(plaintext.data()))};
        DATA_BLOB output{};
        if (!CryptProtectData(&input, L"GPlatform configuration secret", nullptr, nullptr,
            nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output))
        {
            SetError(error, "Windows DPAPI could not protect the configuration secret.");
            return false;
        }
        protectedValue = "dpapi:v1:" + HexEncode(output.pbData, output.cbData);
        SecureZeroMemory(output.pbData, output.cbData);
        LocalFree(output.pbData);
        if (error) error->clear();
        return true;
    }

    bool ConfigurationSecurity::UnprotectSecret(
        std::string_view protectedValue, std::string& plaintext, std::string* error)
    {
        constexpr std::string_view prefix = "dpapi:v1:";
        if (!protectedValue.starts_with(prefix))
        {
            SetError(error, "Secret value is not a supported DPAPI envelope.");
            return false;
        }
        std::vector<BYTE> encrypted;
        if (!HexDecode(protectedValue.substr(prefix.size()), encrypted) ||
            encrypted.size() > static_cast<std::size_t>((std::numeric_limits<DWORD>::max)()))
        {
            SetError(error, "Protected secret envelope is malformed.");
            return false;
        }
        DATA_BLOB input{static_cast<DWORD>(encrypted.size()), encrypted.data()};
        DATA_BLOB output{};
        if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr,
            CRYPTPROTECT_UI_FORBIDDEN, &output))
        {
            SetError(error, "DPAPI could not decrypt the secret for the current Windows user.");
            return false;
        }
        plaintext.assign(reinterpret_cast<const char*>(output.pbData), output.cbData);
        SecureZeroMemory(output.pbData, output.cbData);
        LocalFree(output.pbData);
        if (error) error->clear();
        return true;
    }

    bool ConfigurationSecurity::IsSensitiveKey(std::string_view key)
    {
        std::string normalized;
        normalized.reserve(key.size());
        for (const unsigned char c : key)
            normalized.push_back(static_cast<char>(std::tolower(c)));
        constexpr std::array<std::string_view, 16> markers{
            "secret", "password", "passwd", "token", "api_key", "api-key", "apikey",
            "access_key", "accesskey", "private_key", "private-key", "privatekey", "credential", "client_secret",
            "connection_string", "connectionstring"
        };
        for (const auto marker : markers)
            if (normalized.find(marker) != std::string::npos) return true;
        return false;
    }

    std::string ConfigurationSecurity::Redact(std::string_view key, std::string_view value)
    {
        return IsSensitiveKey(key) ? std::string("[REDACTED]") : std::string(value);
    }
}
