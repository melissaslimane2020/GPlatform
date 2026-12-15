#pragma once
#include "ConfigurationProfile.hpp"
#include "ConfigurationResult.hpp"
#include <map>
namespace GPlatform::Configuration {
class ConfigurationProfileManager { std::map<std::string,ConfigurationProfile,std::less<>> profiles_; public:
 ConfigurationResult<void> Put(ConfigurationProfile p){if(p.name.empty())return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"Profile name is empty");profiles_.insert_or_assign(p.name,std::move(p));return{};}
 const ConfigurationProfile* Find(const std::string& n)const{auto i=profiles_.find(n);return i==profiles_.end()?nullptr:&i->second;}
 bool Erase(const std::string& n){return profiles_.erase(n)!=0;}
};
}

