#if defined(__linux__)
#include <string>
namespace GPlatform::Configuration::Platform {
// Fail closed: use a desktop secret-service adapter supplied by the host application.
// This function deliberately never substitutes plaintext or home-grown encryption.
bool ProtectSecret(const std::string&,std::string&){return false;}
}
#endif

