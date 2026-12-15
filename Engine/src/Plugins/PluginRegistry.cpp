#include "Engine/Plugins/PluginRegistry.hpp"
namespace Engine {
Result<void> PluginRegistry::load(std::unique_ptr<IPlugin> p){if(!p)return Result<void>::failure(ErrorCode::InvalidArgument,"Null plugin");std::string key(p->name());if(key.empty())return Result<void>::failure(ErrorCode::InvalidArgument,"Empty plugin name");if(plugins_.contains(key))return Result<void>::failure(ErrorCode::AlreadyExists,"Plugin already loaded",key);auto r=p->on_load();if(!r)return r;plugins_.emplace(std::move(key),std::move(p));return Result<void>::success();}
Result<void> PluginRegistry::unload(std::string_view n){auto i=plugins_.find(n);if(i==plugins_.end())return Result<void>::failure(ErrorCode::NotFound,"Plugin not found",std::string(n));i->second->on_unload();plugins_.erase(i);return Result<void>::success();}
IPlugin* PluginRegistry::find(std::string_view n)noexcept{auto i=plugins_.find(n);return i==plugins_.end()?nullptr:i->second.get();}
void PluginRegistry::unload_all()noexcept{for(auto& [_,p]:plugins_)p->on_unload();plugins_.clear();}
}
