#include <string>

namespace GPlatform::Configuration::Platform {

// The Android backend deliberately refuses secret operations until the host
// application registers the Android Keystore JNI bridge. It never falls back
// to plaintext or an app-managed software key.
const char* SecretProtectorId() noexcept { return "android-keystore"; }
bool ProtectSecret(const std::string&, std::string&) { return false; }
bool UnprotectSecret(const std::string&, std::string&) { return false; }

}
