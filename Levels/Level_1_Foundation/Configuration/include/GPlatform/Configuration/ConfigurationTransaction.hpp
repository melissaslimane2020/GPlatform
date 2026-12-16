#pragma once
#include "ConfigurationValue.hpp"
#include <map>
#include <string>
namespace GPlatform::Configuration {
class ConfigurationTransaction { std::map<std::string,ConfigurationValue,std::less<>> writes_; bool committed_{false};
public: void Set(std::string k,ConfigurationValue v){writes_.insert_or_assign(std::move(k),std::move(v));} void Erase(std::string k){writes_.insert_or_assign(std::move(k),ConfigurationValue{});} const auto& Writes()const noexcept{return writes_;} bool Committed()const noexcept{return committed_;} void MarkCommitted()noexcept{committed_=true;}
};
}

