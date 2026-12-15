#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"
#include <cstdlib>
#include <exception>
namespace GPlatform::Diagnostics {
std::atomic<CrashReporter*>CrashReporter::active_{nullptr};
DiagnosticResult<void>MinidumpWriter::Write(const std::filesystem::path&){return{DiagnosticError::Unsupported,"native minidump capture is not available in this build"};}
DiagnosticResult<std::filesystem::path>CrashReporter::Write(const CrashReport&r){std::error_code ec;std::filesystem::create_directories(directory_,ec);if(ec)return{DiagnosticError::IoFailure,ec.message()};auto p=directory_/("crash-"+std::to_string(std::chrono::system_clock::now().time_since_epoch().count())+".txt");std::ofstream f(p);if(!f)return{DiagnosticError::IoFailure,"cannot create crash report"};f<<"application="<<r.application<<"\nreason="<<r.reason<<"\nplatform="<<r.platform<<"\nbreadcrumbs:\n";for(auto&b:r.breadcrumbs)f<<"- "<<b<<"\n";f.flush();if(!f)return{DiagnosticError::IoFailure,"cannot flush crash report"};return p;}
DiagnosticResult<void>CrashReporter::InstallTerminateHandler(){CrashReporter*expected=nullptr;if(!active_.compare_exchange_strong(expected,this)&&expected!=this)return{DiagnosticError::AlreadyInitialized,"terminate handler already owned"};std::set_terminate([]{if(auto*r=active_.load()){CrashReport c;c.application="GPlatform";c.reason="std::terminate";c.platform=PlatformDiagnostics::Name();(void)r->Write(c);}std::abort();});return{};}
}
