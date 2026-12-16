#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"
#include <cstdlib>
#include <exception>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>
#endif
namespace GPlatform::Diagnostics {
std::atomic<CrashReporter*>CrashReporter::active_{nullptr};
std::terminate_handler CrashReporter::previousHandler_{nullptr};
CrashReporter::~CrashReporter(){CrashReporter* expected=this;if(active_.compare_exchange_strong(expected,nullptr)){if(std::get_terminate()==&CrashReporter::TerminateHandler&&previousHandler_)std::set_terminate(previousHandler_);previousHandler_=nullptr;}}
DiagnosticResult<void>MinidumpWriter::Write(const std::filesystem::path& path){
#if defined(_WIN32)
 std::error_code ec;if(!path.parent_path().empty())std::filesystem::create_directories(path.parent_path(),ec);if(ec)return{DiagnosticError::IoFailure,ec.message()};
 HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(file==INVALID_HANDLE_VALUE)return{DiagnosticError::IoFailure,"CreateFileW failed while creating minidump"};
 const BOOL ok=MiniDumpWriteDump(GetCurrentProcess(),GetCurrentProcessId(),file,MiniDumpNormal,nullptr,nullptr,nullptr);
 const DWORD error=ok?ERROR_SUCCESS:GetLastError();CloseHandle(file);
 if(!ok){std::filesystem::remove(path,ec);return{DiagnosticError::IoFailure,"MiniDumpWriteDump failed with Win32 error "+std::to_string(error)};}
 return{};
#else
 (void)path;return{DiagnosticError::Unsupported,"native minidump capture is unsupported on this platform"};
#endif
}
DiagnosticResult<std::filesystem::path>CrashReporter::Write(const CrashReport&r){std::error_code ec;std::filesystem::create_directories(directory_,ec);if(ec)return{DiagnosticError::IoFailure,ec.message()};auto p=directory_/("crash-"+std::to_string(std::chrono::system_clock::now().time_since_epoch().count())+".txt");std::ofstream f(p);if(!f)return{DiagnosticError::IoFailure,"cannot create crash report"};auto dumpPath=p;dumpPath.replace_extension(".dmp");auto dumpResult=MinidumpWriter::Write(dumpPath);const std::string dumpStatus=dumpResult?std::string("written"):dumpResult.Message();f<<"application="<<r.application<<"\nreason="<<r.reason<<"\nplatform="<<r.platform<<"\nminidump="<<dumpStatus<<"\nbreadcrumbs:\n";for(auto&b:r.breadcrumbs)f<<"- "<<b<<"\n";f.flush();if(!f)return{DiagnosticError::IoFailure,"cannot flush crash report"};return p;}
void CrashReporter::TerminateHandler()noexcept{if(auto*r=active_.load()){CrashReport c;c.application="GPlatform";c.reason="std::terminate";c.platform=PlatformDiagnostics::Name();(void)r->Write(c);}auto previous=previousHandler_;if(previous&&previous!=&CrashReporter::TerminateHandler)previous();std::abort();}
DiagnosticResult<void>CrashReporter::InstallTerminateHandler(){CrashReporter*expected=nullptr;if(!active_.compare_exchange_strong(expected,this)){if(expected==this)return{};return{DiagnosticError::AlreadyInitialized,"terminate handler already owned"};}previousHandler_=std::set_terminate(&CrashReporter::TerminateHandler);return{};}
}
