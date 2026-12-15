#pragma once
#include "Engine/Core/Error.hpp"
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
namespace Engine {
class IPlugin{public:virtual ~IPlugin()=default;virtual std::string_view name()const noexcept=0;virtual std::vector<std::string> dependencies()const{return {};}virtual std::vector<std::string> required_capabilities()const{return {};}virtual Result<void> on_load()=0;virtual void on_unload()noexcept=0;};
class PluginRegistry{std::map<std::string,std::unique_ptr<IPlugin>,std::less<>> plugins_;public:~PluginRegistry(){unload_all();}Result<void> load(std::unique_ptr<IPlugin>);Result<void> unload(std::string_view);IPlugin* find(std::string_view)noexcept;std::size_t size()const noexcept{return plugins_.size();}void unload_all()noexcept;};
}
