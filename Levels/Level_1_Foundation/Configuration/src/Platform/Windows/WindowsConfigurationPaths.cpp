#include "GPlatform/Configuration/PlatformPaths.hpp"
#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#include <string>
namespace GPlatform::Configuration::Platform {
std::wstring UserConfigurationDirectory(){PWSTR p=nullptr;if(FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData,KF_FLAG_CREATE,nullptr,&p)))return {};std::wstring r=p;CoTaskMemFree(p);return r+L"\\GPlatform";}
}
#endif

