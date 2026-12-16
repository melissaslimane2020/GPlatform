#pragma once
#include "ConfigurationResult.hpp"
#include "ConfigurationSnapshot.hpp"
#include <string>
namespace GPlatform::Configuration { class ConfigurationRecovery { public: ConfigurationResult<ConfigurationSnapshot> Recover(const std::string& primary,const std::string& backup)const; }; }

