#if defined(__APPLE__)
#include <string>
namespace GPlatform::Configuration::Platform {
// Fail closed until the host links the Security.framework Keychain adapter.
bool ProtectSecret(const std::string&,std::string&){return false;}
}
#endif

