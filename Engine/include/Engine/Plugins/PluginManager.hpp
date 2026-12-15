#pragma once
#include "Engine/Plugins/DynamicLibrary.hpp"
#include "Engine/Plugins/PluginRegistry.hpp"
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
namespace Engine {
using PluginCreateFn=IPlugin*(*)();using PluginDestroyFn=void(*)(IPlugin*);
class PluginManager{struct Loaded{DynamicLibrary library;IPlugin* instance{};PluginDestroyFn destroy{};std::vector<std::string> dependencies;Loaded()=default;Loaded(const Loaded&)=delete;Loaded& operator=(const Loaded&)=delete;Loaded(Loaded&& other)noexcept:library(std::move(other.library)),instance(std::exchange(other.instance,nullptr)),destroy(std::exchange(other.destroy,nullptr)),dependencies(std::move(other.dependencies)){}~Loaded(){if(instance){instance->on_unload();if(destroy)destroy(instance);}}};std::map<std::string,Loaded,std::less<>> loaded_;
public:~PluginManager();Result<void> load(const std::filesystem::path&);Result<void> unload(std::string_view);IPlugin* find(std::string_view)noexcept;std::size_t size()const noexcept{return loaded_.size();}void unload_all()noexcept;};
}
