#pragma once
#include "ConfigurationProvider.hpp"
#include <map>
#include <utility>
namespace GPlatform::Configuration {
class ConfigurationLayer final:public ConfigurationProvider {
 std::map<std::string,ConfigurationValue,std::less<>> values_;
public:
 void Set(std::string key,ConfigurationValue value){values_.insert_or_assign(std::move(key),std::move(value));}
 bool Erase(const std::string& key){return values_.erase(key)!=0;}
 std::optional<ConfigurationValue> Get(const std::string& key)const override {auto i=values_.find(key);return i==values_.end()?std::nullopt:std::optional<ConfigurationValue>(i->second);}
 const auto& Values()const noexcept{return values_;}
};
}
