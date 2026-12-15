#include "GPlatform/Configuration/ConfigurationResult.hpp"
#include <string>
namespace GPlatform::Configuration {
class SecretProtector {public: virtual ~SecretProtector()=default;virtual ConfigurationResult<std::string> Protect(const std::string&)=0;virtual ConfigurationResult<std::string> Unprotect(const std::string&)=0;};
}

