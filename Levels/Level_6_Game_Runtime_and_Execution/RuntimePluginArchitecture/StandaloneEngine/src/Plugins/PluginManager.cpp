#include "Engine/Plugins/PluginManager.hpp"
#include "Engine/Plugins/PluginABI.hpp"
#include <algorithm>
#include <exception>
namespace Engine {
PluginManager::~PluginManager(){unload_all();}
Result<std::shared_ptr<PluginManager::Loaded>> PluginManager::prepare(const std::filesystem::path&p){
 if(!policy_.allow_in_process_execution)return Result<std::shared_ptr<Loaded>>::failure(ErrorCode::InvalidState,"Native in-process plugins are disabled: no OS process sandbox is configured; use only an explicitly trusted plugin after enabling the unsafe in-process mode",p.string());
 auto report=validate_plugin_file(p,policy_);if(!report)return Result<std::shared_ptr<Loaded>>::failure(report.error());
 auto item=std::make_shared<Loaded>();auto opened=item->library.open(report.value().canonical_path);if(!opened)return Result<std::shared_ptr<Loaded>>::failure(opened.error());
 auto abi_fn=reinterpret_cast<EngineGetPluginAbiDescriptorFn>(item->library.symbol("EngineGetPluginAbiDescriptor"));
 if(!abi_fn)return Result<std::shared_ptr<Loaded>>::failure(ErrorCode::InvalidState,"Plugin ABI descriptor export is missing; legacy/unversioned plugins are rejected",p.string());
 const PluginAbiDescriptor* descriptor=nullptr;
 try{descriptor=abi_fn();}catch(...){return Result<std::shared_ptr<Loaded>>::failure(ErrorCode::InvalidState,"Plugin ABI descriptor query threw",p.string());}
 if(!descriptor)return Result<std::shared_ptr<Loaded>>::failure(ErrorCode::InvalidState,"Plugin ABI descriptor is null",p.string());
 if(!is_plugin_abi_compatible(*descriptor))return Result<std::shared_ptr<Loaded>>::failure(ErrorCode::InvalidState,"Plugin ABI is incompatible with this Engine build",p.string());
 auto create=reinterpret_cast<PluginCreateFn>(item->library.symbol("EngineCreatePlugin"));auto destroy=reinterpret_cast<PluginDestroyFn>(item->library.symbol("EngineDestroyPlugin"));
 if(!create||!destroy)return Result<std::shared_ptr<Loaded>>::failure(ErrorCode::NotFound,"Required plugin factory/destructor exports are missing",p.string());
 IPlugin*raw=nullptr;try{raw=create();}catch(const std::exception&e){return Result<std::shared_ptr<Loaded>>::failure(ErrorCode::Internal,e.what(),p.string());}catch(...){return Result<std::shared_ptr<Loaded>>::failure(ErrorCode::Internal,"Plugin factory threw",p.string());}
 if(!raw)return Result<std::shared_ptr<Loaded>>::failure(ErrorCode::Internal,"Plugin factory returned null",p.string());
 item->instance=raw;item->destroy=destroy;std::string name;std::vector<std::string>caps;
 try{name=raw->name();item->dependencies=raw->dependencies();caps=raw->required_capabilities();}catch(const std::exception&e){return Result<std::shared_ptr<Loaded>>::failure(ErrorCode::Internal,e.what(),"plugin metadata");}catch(...){return Result<std::shared_ptr<Loaded>>::failure(ErrorCode::Internal,"Plugin metadata threw");}
 if(name.empty()||name.size()>128)return Result<std::shared_ptr<Loaded>>::failure(ErrorCode::InvalidArgument,"Plugin name empty or too long",name);
 std::sort(caps.begin(),caps.end());if(std::adjacent_find(caps.begin(),caps.end())!=caps.end())return Result<std::shared_ptr<Loaded>>::failure(ErrorCode::InvalidArgument,"Duplicate requested capability",name);
 for(auto&c:caps)if(c.empty()||!policy_.granted_capabilities.contains(c))return Result<std::shared_ptr<Loaded>>::failure(ErrorCode::InvalidState,"Unapproved plugin capability: "+c,name);
 std::sort(item->dependencies.begin(),item->dependencies.end());if(std::adjacent_find(item->dependencies.begin(),item->dependencies.end())!=item->dependencies.end())return Result<std::shared_ptr<Loaded>>::failure(ErrorCode::InvalidArgument,"Duplicate dependency",name);
 {std::lock_guard lock(mutex_);for(auto&d:item->dependencies)if(d.empty()||!loaded_.contains(d))return Result<std::shared_ptr<Loaded>>::failure(ErrorCode::InvalidState,"Plugin dependency is not loaded: "+d,name);}
 Result<void>started=Result<void>::success();try{started=raw->on_load();}catch(const std::exception&e){return Result<std::shared_ptr<Loaded>>::failure(ErrorCode::Internal,e.what(),name);}catch(...){return Result<std::shared_ptr<Loaded>>::failure(ErrorCode::Internal,"Plugin on_load threw",name);}
 if(!started)return Result<std::shared_ptr<Loaded>>::failure(started.error());item->initialized=true;return Result<std::shared_ptr<Loaded>>::success(std::move(item));
}
Result<void> PluginManager::load_impl(const std::filesystem::path&p){std::lock_guard life(lifecycle_mutex_);auto candidate=prepare(p);if(!candidate)return Result<void>::failure(candidate.error());const auto name=std::string(candidate.value()->instance->name());std::lock_guard lock(mutex_);if(loaded_.contains(name))return Result<void>::failure(ErrorCode::AlreadyExists,"Plugin already loaded",name);loaded_.emplace(name,std::move(candidate.value()));return Result<void>::success();}
Result<void> PluginManager::reload_impl(const std::filesystem::path&p){std::lock_guard life(lifecycle_mutex_);auto candidate=prepare(p);if(!candidate)return Result<void>::failure(candidate.error());const auto name=std::string(candidate.value()->instance->name());std::shared_ptr<Loaded>old;{std::lock_guard lock(mutex_);auto i=loaded_.find(name);if(i==loaded_.end())return Result<void>::failure(ErrorCode::NotFound,"Cannot reload a plugin that is not active",name);for(auto&[other,plugin]:loaded_)if(other!=name&&std::find(plugin->dependencies.begin(),plugin->dependencies.end(),name)!=plugin->dependencies.end())return Result<void>::failure(ErrorCode::InvalidState,"Reload would invalidate dependent plugin: "+other,name);old=std::move(i->second);i->second=std::move(candidate.value());}old.reset();return Result<void>::success();}
Result<void> PluginManager::unload_impl(std::string_view n){std::lock_guard life(lifecycle_mutex_);std::shared_ptr<Loaded>old;{std::lock_guard lock(mutex_);auto i=loaded_.find(n);if(i==loaded_.end())return Result<void>::failure(ErrorCode::NotFound,"Plugin not loaded",std::string(n));for(auto&[name,p]:loaded_)if(name!=n&&std::find(p->dependencies.begin(),p->dependencies.end(),n)!=p->dependencies.end())return Result<void>::failure(ErrorCode::InvalidState,"Plugin required by "+name,std::string(n));old=std::move(i->second);loaded_.erase(i);}old.reset();return Result<void>::success();}

Result<void> PluginManager::load(const std::filesystem::path& p){if(security_)return Result<void>::failure(ErrorCode::InvalidState,"Secure PluginManager requires an authorized context");return load_impl(p);}
Result<void> PluginManager::reload(const std::filesystem::path& p){if(security_)return Result<void>::failure(ErrorCode::InvalidState,"Secure PluginManager requires an authorized context");return reload_impl(p);}
Result<void> PluginManager::unload(std::string_view n){if(security_)return Result<void>::failure(ErrorCode::InvalidState,"Secure PluginManager requires an authorized context");return unload_impl(n);}
Result<void> PluginManager::load(const std::filesystem::path& p,const RuntimeSecurityContext& c){if(!security_)return Result<void>::failure(ErrorCode::InvalidState,"No runtime security authority configured");auto a=security_->authorize(c,SecurityCapability::PluginLoad);if(!a)return a;return load_impl(p);}
Result<void> PluginManager::reload(const std::filesystem::path& p,const RuntimeSecurityContext& c){if(!security_)return Result<void>::failure(ErrorCode::InvalidState,"No runtime security authority configured");auto a=security_->authorize(c,SecurityCapability::PluginReload);if(!a)return a;return reload_impl(p);}
Result<void> PluginManager::unload(std::string_view n,const RuntimeSecurityContext& c){if(!security_)return Result<void>::failure(ErrorCode::InvalidState,"No runtime security authority configured");auto a=security_->authorize(c,SecurityCapability::PluginUnload);if(!a)return a;return unload_impl(n);}

std::shared_ptr<IPlugin> PluginManager::acquire(std::string_view n)const{std::lock_guard lock(mutex_);auto i=loaded_.find(n);if(i==loaded_.end())return {};auto owner=i->second;auto*instance=owner->instance;return std::shared_ptr<IPlugin>(std::move(owner),instance);}
IPlugin*PluginManager::find(std::string_view n)noexcept{std::lock_guard lock(mutex_);auto i=loaded_.find(n);return i==loaded_.end()?nullptr:i->second->instance;}
std::size_t PluginManager::size()const noexcept{std::lock_guard lock(mutex_);return loaded_.size();}
void PluginManager::unload_all()noexcept{std::lock_guard life(lifecycle_mutex_);std::map<std::string,std::shared_ptr<Loaded>,std::less<>>old;{std::lock_guard lock(mutex_);old.swap(loaded_);}while(!old.empty()){auto i=std::find_if(old.begin(),old.end(),[&](auto&c){return std::none_of(old.begin(),old.end(),[&](auto&o){return o.first!=c.first&&std::find(o.second->dependencies.begin(),o.second->dependencies.end(),c.first)!=o.second->dependencies.end();});});if(i==old.end())i=old.begin();old.erase(i);}}
}
