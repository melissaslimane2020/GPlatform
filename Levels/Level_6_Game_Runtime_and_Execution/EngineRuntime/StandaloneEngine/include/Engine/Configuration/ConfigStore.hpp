#pragma once
#include "Engine/Core/Error.hpp"
#include <map>
#include <string>
#include <string_view>
namespace Engine {
class ConfigStore{std::map<std::string,std::string,std::less<>> values_;public:Result<void> set(std::string,std::string);bool contains(std::string_view)const;Result<std::string> get_string(std::string_view)const;Result<long long> get_integer(std::string_view)const;Result<bool> get_boolean(std::string_view)const;static Result<ConfigStore> parse(std::string_view);std::string serialize()const;std::size_t size()const noexcept{return values_.size();}};
}
