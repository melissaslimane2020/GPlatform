#pragma once
#include "ConfigurationProvider.hpp"
#include <vector>
namespace GPlatform::Configuration {
class ConfigurationResolver { std::vector<const ConfigurationProvider*> layers_; public: void AddLayer(const ConfigurationProvider& p){layers_.push_back(&p);} std::optional<ConfigurationValue> Resolve(const std::string& key)const {for(auto i=layers_.rbegin();i!=layers_.rend();++i)if(auto v=(*i)->Get(key))return v;return std::nullopt;} };
}

