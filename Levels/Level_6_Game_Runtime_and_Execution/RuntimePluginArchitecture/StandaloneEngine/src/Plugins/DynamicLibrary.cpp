#include "Engine/Plugins/DynamicLibrary.hpp"
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif
namespace Engine {
DynamicLibrary::~DynamicLibrary(){close();}
DynamicLibrary::DynamicLibrary(DynamicLibrary&& o)noexcept:handle_(o.handle_){o.handle_=nullptr;}
DynamicLibrary& DynamicLibrary::operator=(DynamicLibrary&& o)noexcept{if(this!=&o){close();handle_=o.handle_;o.handle_=nullptr;}return *this;}
Result<void> DynamicLibrary::open(const std::filesystem::path& p){if(handle_)return Result<void>::failure(ErrorCode::InvalidState,"Library already open");
#ifdef _WIN32
 handle_=static_cast<void*>(LoadLibraryW(p.c_str()));
#else
 handle_=dlopen(p.c_str(),RTLD_NOW|RTLD_LOCAL);
#endif
 if(!handle_)return Result<void>::failure(ErrorCode::Io,"Unable to load dynamic library",p.string());return Result<void>::success();}
void DynamicLibrary::close()noexcept{if(!handle_)return;
#ifdef _WIN32
 FreeLibrary(static_cast<HMODULE>(handle_));
#else
 dlclose(handle_);
#endif
 handle_=nullptr;}
void* DynamicLibrary::symbol(const char* n)const noexcept{if(!handle_||!n)return nullptr;
#ifdef _WIN32
 return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(handle_),n));
#else
 return dlsym(handle_,n);
#endif
}
}
