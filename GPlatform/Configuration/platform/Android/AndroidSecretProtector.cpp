#if defined(__ANDROID__)
#include <string>
namespace GPlatform::Configuration::Platform {
// Fail closed unless the Android Keystore JNI adapter is provided by the embedding app.
bool ProtectSecret(const std::string&,std::string&){return false;}
}
#endif

