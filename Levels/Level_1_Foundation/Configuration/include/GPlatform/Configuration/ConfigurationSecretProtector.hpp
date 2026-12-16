#pragma once
#include "ConfigurationResult.hpp"
#include <memory>
#include <string>
namespace GPlatform::Configuration {
class ConfigurationSecretProtector {
public:
 virtual ~ConfigurationSecretProtector()=default;
 virtual ConfigurationResult<std::string> Protect(const std::string& plaintext)=0;
 virtual ConfigurationResult<std::string> Unprotect(const std::string& ciphertext)=0;
};
std::shared_ptr<ConfigurationSecretProtector> CreatePlatformSecretProtector();
}
