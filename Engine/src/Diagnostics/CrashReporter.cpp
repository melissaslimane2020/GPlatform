#include "Engine/Diagnostics/CrashReporter.hpp"
#include <chrono>
#include <cstdlib>
#include <exception>
#include <fstream>
namespace Engine {
std::filesystem::path CrashReporter::path_;
namespace {std::terminate_handler previous_handler=nullptr;}
void CrashReporter::handler(){try{if(!path_.parent_path().empty())std::filesystem::create_directories(path_.parent_path());std::ofstream f(path_,std::ios::app);f<<"Engine fatal termination\n";if(auto e=std::current_exception()){try{std::rethrow_exception(e);}catch(const std::exception& x){f<<"exception: "<<x.what()<<'\n';}catch(...){f<<"exception: unknown\n";}}f<<"steady_clock_ns: "<<std::chrono::steady_clock::now().time_since_epoch().count()<<'\n';}catch(...){}std::abort();}
void CrashReporter::install(std::filesystem::path p){path_=std::move(p);if(!previous_handler)previous_handler=std::set_terminate(handler);else std::set_terminate(handler);}
void CrashReporter::uninstall(){if(previous_handler){std::set_terminate(previous_handler);previous_handler=nullptr;}}
}
