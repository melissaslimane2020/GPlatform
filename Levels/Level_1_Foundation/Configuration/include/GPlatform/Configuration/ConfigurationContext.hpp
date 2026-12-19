#pragma once
#include <string>
#include <vector>
namespace GPlatform::Configuration {
struct ConfigurationContext { std::string application, environment, profile, platform, project, user, organization; std::vector<std::string> features; };
}