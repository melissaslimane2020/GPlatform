#include "GPlatform/Configuration/ConfigurationSecretProtector.hpp"
#include <utility>
namespace GPlatform::Configuration::Platform {
bool ProtectSecret(const std::string&,std::string&);
bool UnprotectSecret(const std::string&,std::string&);
}
namespace GPlatform::Configuration {
namespace {
class NativeSecretProtector final:public ConfigurationSecretProtector {
public:
 ConfigurationResult<std::string> Protect(const std::string& input)override{std::string output;if(!Platform::ProtectSecret(input,output))return ConfigurationResult<std::string>::Failure(ConfigurationErrorCode::Security,"Native secure-storage protection is unavailable or failed");return output;}
 ConfigurationResult<std::string> Unprotect(const std::string& input)override{std::string output;if(!Platform::UnprotectSecret(input,output))return ConfigurationResult<std::string>::Failure(ConfigurationErrorCode::Security,"Native secure-storage decryption is unavailable or failed");return output;}
};
}
std::shared_ptr<ConfigurationSecretProtector> CreatePlatformSecretProtector(){return std::make_shared<NativeSecretProtector>();}
}
