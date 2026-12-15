#pragma once
#include "Engine/Configuration/ConfigStore.hpp"
#include "Engine/Platform/IFileSystem.hpp"
#include <functional>
#include <utility>
#include <vector>
namespace Engine {
class LayeredConfig{std::vector<ConfigStore> layers_;std::function<void(std::string_view)> change_callback_;public:void push_layer(ConfigStore);bool contains(std::string_view)const;Result<std::string> get_string(std::string_view)const;Result<long long> get_integer(std::string_view)const;Result<bool> get_boolean(std::string_view)const;void set_change_callback(std::function<void(std::string_view)> cb){change_callback_=std::move(cb);}Result<void> set_runtime(std::string,std::string);Result<void> save_user(IFileSystem&,const std::filesystem::path&)const;Result<void> load_user(IFileSystem&,const std::filesystem::path&);};
}
