#pragma once
#include "Engine/Plugins/DynamicLibrary.hpp"
#include "Engine/Plugins/PluginRegistry.hpp"
#include "Engine/Plugins/PluginSecurity.hpp"
#include "Engine/Security/RuntimeSecurity.hpp"
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>
namespace Engine {
using PluginCreateFn=IPlugin*(*)();using PluginDestroyFn=void(*)(IPlugin*);
class PluginManager{
 struct Loaded{DynamicLibrary library;IPlugin*instance{};PluginDestroyFn destroy{};std::vector<std::string>dependencies;bool initialized{};Loaded()=default;Loaded(const Loaded&)=delete;Loaded&operator=(const Loaded&)=delete;~Loaded(){if(instance){if(initialized){try{instance->on_unload();}catch(...){}}if(destroy){try{destroy(instance);}catch(...){}}}}};
 PluginSecurityPolicy policy_;RuntimeSecurityAuthority* security_{};mutable std::mutex mutex_;std::mutex lifecycle_mutex_;std::map<std::string,std::shared_ptr<Loaded>,std::less<>>loaded_;
 Result<std::shared_ptr<Loaded>> prepare(const std::filesystem::path&);
 Result<void> load_impl(const std::filesystem::path&);Result<void> reload_impl(const std::filesystem::path&);Result<void> unload_impl(std::string_view);
public:
 explicit PluginManager(PluginSecurityPolicy p={},RuntimeSecurityAuthority* security=nullptr):policy_(std::move(p)),security_(security){}~PluginManager();PluginManager(const PluginManager&)=delete;PluginManager&operator=(const PluginManager&)=delete;
 Result<void> load(const std::filesystem::path&);Result<void> reload(const std::filesystem::path&);Result<void> unload(std::string_view);
 Result<void> load(const std::filesystem::path&,const RuntimeSecurityContext&);Result<void> reload(const std::filesystem::path&,const RuntimeSecurityContext&);Result<void> unload(std::string_view,const RuntimeSecurityContext&);
 std::shared_ptr<IPlugin> acquire(std::string_view)const;IPlugin*find(std::string_view)noexcept;std::size_t size()const noexcept;void unload_all()noexcept;
};
}
