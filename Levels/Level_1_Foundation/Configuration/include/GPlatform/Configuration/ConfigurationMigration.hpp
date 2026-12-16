#pragma once
#include "ConfigurationResult.hpp"
#include "ConfigurationSnapshot.hpp"
#include <functional>
#include <map>
namespace GPlatform::Configuration {
class ConfigurationMigration { std::map<unsigned,std::function<ConfigurationResult<void>(ConfigurationSnapshot&)>> steps_;
public: ConfigurationResult<void> Register(unsigned from,std::function<ConfigurationResult<void>(ConfigurationSnapshot&)> f){if(!f||steps_.contains(from))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"Invalid or duplicate migration");steps_.emplace(from,std::move(f));return{};}
 ConfigurationResult<void> Migrate(unsigned& version,unsigned target,ConfigurationSnapshot& s)const{while(version<target){auto i=steps_.find(version);if(i==steps_.end())return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Unsupported,"Missing migration step");auto r=i->second(s);if(!r)return r;++version;}return{};}
};
}

