#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"
#include <sstream>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif
namespace GPlatform::Diagnostics {
std::string PlatformDiagnostics::Name(){
#if defined(_WIN32)
 return "Windows";
#elif defined(__ANDROID__)
 return "Android";
#elif defined(__APPLE__)
 return "Apple";
#elif defined(__linux__)
 return "Linux";
#else
 return "Unknown";
#endif
}
std::uint64_t PlatformDiagnostics::ProcessId(){
#if defined(_WIN32)
 return GetCurrentProcessId();
#else
 return static_cast<std::uint64_t>(getpid());
#endif
}
std::size_t PlatformDiagnostics::HardwareConcurrency(){return std::max(1u,std::thread::hardware_concurrency());}
bool PlatformCrashHandler::SupportsNativeMinidump(){
#if defined(_WIN32)
 return true;
#else
 return false;
#endif
}
}
