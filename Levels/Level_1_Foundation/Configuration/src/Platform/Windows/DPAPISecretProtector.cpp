#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincrypt.h>
#include <limits>
#include <string>

namespace GPlatform::Configuration::Platform {

const char* SecretProtectorId() noexcept { return "windows-dpapi"; }

bool ProtectSecret(const std::string& input, std::string& output) {
    output.clear();
    if (input.empty() || input.size() > std::numeric_limits<DWORD>::max()) return false;
    DATA_BLOB in{static_cast<DWORD>(input.size()),
                 reinterpret_cast<BYTE*>(const_cast<char*>(input.data()))};
    DATA_BLOB out{};
    if (!::CryptProtectData(&in, L"GPlatform Configuration Secret v1", nullptr,
                            nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return false;
    try {
        output.assign(reinterpret_cast<const char*>(out.pbData), out.cbData);
    } catch (...) {
        ::SecureZeroMemory(out.pbData, out.cbData);
        ::LocalFree(out.pbData);
        throw;
    }
    ::SecureZeroMemory(out.pbData, out.cbData);
    ::LocalFree(out.pbData);
    return !output.empty();
}

bool UnprotectSecret(const std::string& input, const std::string& providerId,
                      std::string& output) {
    output.clear();
    if (providerId != SecretProtectorId()) return false;
    if (input.empty() || input.size() > std::numeric_limits<DWORD>::max()) return false;
    DATA_BLOB in{static_cast<DWORD>(input.size()),
                 reinterpret_cast<BYTE*>(const_cast<char*>(input.data()))};
    DATA_BLOB out{};
    if (!::CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr,
                              CRYPTPROTECT_UI_FORBIDDEN, &out)) return false;
    try {
        output.assign(reinterpret_cast<const char*>(out.pbData), out.cbData);
    } catch (...) {
        ::SecureZeroMemory(out.pbData, out.cbData);
        ::LocalFree(out.pbData);
        throw;
    }
    ::SecureZeroMemory(out.pbData, out.cbData);
    ::LocalFree(out.pbData);
    return !output.empty();
}

}
#endif
