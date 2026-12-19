#pragma once
#include <string>
#include <vector>
namespace GPlatform::Configuration {
struct ConfigurationContext {
 std::string application, environment, profile, platform, project, user, organization;
 std::string device, workspace, session, task, tenant, policy_scope;
 std::vector<std::string> features;
};
}
