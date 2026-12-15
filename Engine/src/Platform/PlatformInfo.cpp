#include "Engine/Platform/PlatformInfo.hpp"
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <thread>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#elif __APPLE__
#include <mach-o/dyld.h>
#else
#include <unistd.h>
#include <limits.h>
#endif
namespace Engine {
std::string_view PlatformInfo::name()noexcept{
#ifdef _WIN32
 return "Windows";
#elif __APPLE__
 return "Apple";
#elif __linux__
 return "Linux";
#else
 return "Unknown";
#endif
}
unsigned PlatformInfo::hardware_threads()noexcept{return std::thread::hardware_concurrency();}
std::string PlatformInfo::environment(std::string_view k){std::string key(k);auto p=std::getenv(key.c_str());return p?p:"";}
std::string PlatformInfo::executable_path(){
#ifdef _WIN32
 wchar_t b[32768];auto n=GetModuleFileNameW(nullptr,b,32768);return n?std::filesystem::path(std::wstring(b,n)).string():std::string{};
#elif __APPLE__
 std::uint32_t size=0;_NSGetExecutablePath(nullptr,&size);std::string b(size,'\0');if(_NSGetExecutablePath(b.data(),&size)!=0)return {};b.resize(std::char_traits<char>::length(b.c_str()));return b;
#elif __linux__
 char b[PATH_MAX];auto n=readlink("/proc/self/exe",b,sizeof(b)-1);if(n<0)return {};b[n]=0;return b;
#else
 return {};
#endif
}
}
