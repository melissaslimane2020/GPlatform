#pragma once
#include "Engine/Plugins/DynamicLibrary.hpp"
#include "Engine/Plugins/PluginRegistry.hpp"
#include <filesystem>
#include <map>
namespace Engine {
using PluginCreateFn=IPlugin*(*)();using PluginDestroyFn=void(*)(IPlugin*);
class PluginManager{struct Loaded{DynamicLibrary library;IPlugin* instance{};PluginDestroyFn destroy{};};std::map<std::string,Loaded,std::less<>> loaded_;
public:~PluginManager();Result<void> load(const std::filesystem::path&);Result<void> unload(std::string_view);IPlugin* find(std::string_view)noexcept;std::size_t size()const noexcept{return loaded_.size();}void unload_all()noexcept;};
}
