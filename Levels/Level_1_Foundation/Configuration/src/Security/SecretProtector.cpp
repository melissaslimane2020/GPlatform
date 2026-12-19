#include "GPlatform/Configuration/ConfigurationSecretProtector.hpp"
#include <cctype>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace GPlatform::Configuration::Platform {
bool ProtectSecret(const std::string&, std::string&);
bool UnprotectSecret(const std::string&, const std::string&, std::string&);
const char* SecretProtectorId() noexcept;
}

namespace GPlatform::Configuration {
namespace {
constexpr std::string_view kEnvelopePrefix = "gpcs-secret:v1:";
constexpr char kHex[] = "0123456789abcdef";

std::string HexEncode(std::string_view bytes) {
    std::string result;
    result.reserve(bytes.size() * 2);
    for (const unsigned char byte : bytes) {
        result.push_back(kHex[byte >> 4]);
        result.push_back(kHex[byte & 0x0f]);
    }
    return result;
}

bool HexDecode(std::string_view encoded, std::string& bytes) {
    if (encoded.empty() || encoded.size() % 2 != 0) return false;
    auto digit = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    bytes.clear();
    bytes.reserve(encoded.size() / 2);
    for (std::size_t i = 0; i < encoded.size(); i += 2) {
        const int high = digit(encoded[i]);
        const int low = digit(encoded[i + 1]);
        if (high < 0 || low < 0) {
            bytes.clear();
            return false;
        }
        bytes.push_back(static_cast<char>((high << 4) | low));
    }
    return true;
}

class NativeSecretProtector final : public ConfigurationSecretProtector {
public:
    ConfigurationResult<std::string> Protect(const std::string& plaintext) override {
        if (plaintext.empty()) {
            return ConfigurationResult<std::string>::Failure(
                ConfigurationErrorCode::InvalidArgument, "Empty secret values are not protectable");
        }
        std::string protectedBytes;
        if (!Platform::ProtectSecret(plaintext, protectedBytes) || protectedBytes.empty()) {
            return ConfigurationResult<std::string>::Failure(
                ConfigurationErrorCode::Security, "Native secure-storage protection failed");
        }
        return std::string(kEnvelopePrefix) + Platform::SecretProtectorId() + ":" +
               HexEncode(protectedBytes);
    }

    ConfigurationResult<std::string> Unprotect(const std::string& envelope) override {
        std::string_view provider;
        std::string_view payload;
        if (envelope.rfind(kEnvelopePrefix, 0) == 0) {
            const auto providerEnd = envelope.find(':', kEnvelopePrefix.size());
            if (providerEnd == std::string::npos) {
                return ConfigurationResult<std::string>::Failure(
                    ConfigurationErrorCode::Corrupt, "Secret envelope provider metadata is malformed");
            }
            provider = std::string_view(envelope.data() + kEnvelopePrefix.size(),
                                        providerEnd - kEnvelopePrefix.size());
            payload = std::string_view(envelope).substr(providerEnd + 1);
        } else if (envelope.rfind("dpapi:v1:", 0) == 0 &&
                   std::string_view(Platform::SecretProtectorId()) == "windows-dpapi") {
            // Read-only compatibility for the previous Windows DPAPI envelope.
            provider = "windows-dpapi";
            payload = std::string_view(envelope).substr(std::string_view("dpapi:v1:").size());
        } else {
            return ConfigurationResult<std::string>::Failure(
                ConfigurationErrorCode::Security, "Secret envelope version or format is unsupported");
        }
        const std::string currentProvider = Platform::SecretProtectorId();
        const bool supportedProvider = provider == currentProvider ||
            (currentProvider == "android-keystore-aes-gcm-v2" &&
             provider == "android-keystore-aes-gcm-v1");
        if (!supportedProvider) {
            return ConfigurationResult<std::string>::Failure(
                ConfigurationErrorCode::Security, "Secret envelope belongs to an unsupported platform key version");
        }
        std::string protectedBytes;
        if (!HexDecode(payload, protectedBytes)) {
            return ConfigurationResult<std::string>::Failure(
                ConfigurationErrorCode::Corrupt, "Secret envelope payload is malformed");
        }
        std::string plaintext;
        if (!Platform::UnprotectSecret(protectedBytes, std::string(provider), plaintext)) {
            return ConfigurationResult<std::string>::Failure(
                ConfigurationErrorCode::Security, "Native secure-storage decryption failed");
        }
        return plaintext;
    }
};
}

std::shared_ptr<ConfigurationSecretProtector> CreatePlatformSecretProtector() {
    return std::make_shared<NativeSecretProtector>();
}
}
