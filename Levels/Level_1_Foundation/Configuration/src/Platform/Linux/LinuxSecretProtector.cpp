#include <string>
namespace GPlatform::Configuration::Platform {
// Intentionally fail closed until this platform's native credential-store bridge is linked.
bool ProtectSecret(const std::string&,std::string&){return false;}
bool UnprotectSecret(const std::string&,std::string&){return false;}
}
