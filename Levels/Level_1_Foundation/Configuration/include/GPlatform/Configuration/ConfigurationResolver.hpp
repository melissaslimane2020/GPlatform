#pragma once
#include "ConfigurationProvider.hpp"
#include "ConfigurationPath.hpp"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
namespace GPlatform::Configuration {
enum class ConfigurationLayerKind { Defaults, Application, Environment, Organization, Tenant, Project, Workspace, User, Device, Session, Task, Runtime, Policy, Custom };
enum class ConfigurationOverridePolicy { Overrideable, Enforced };
constexpr int ConfigurationLayerPrecedence(ConfigurationLayerKind k) noexcept {
 switch(k){case ConfigurationLayerKind::Defaults:return 100;case ConfigurationLayerKind::Application:return 200;
 case ConfigurationLayerKind::Environment:return 300;case ConfigurationLayerKind::Organization:return 400;
 case ConfigurationLayerKind::Tenant:return 500;case ConfigurationLayerKind::Project:return 600;
 case ConfigurationLayerKind::Workspace:return 700;case ConfigurationLayerKind::User:return 800;
 case ConfigurationLayerKind::Device:return 900;case ConfigurationLayerKind::Session:return 1000;
 case ConfigurationLayerKind::Task:return 1100;case ConfigurationLayerKind::Runtime:return 1200;
 case ConfigurationLayerKind::Policy:return 1300;case ConfigurationLayerKind::Custom:return 0;}return 0;
}
struct ConfigurationLayerDecision {
 std::string identity; ConfigurationLayerKind kind{ConfigurationLayerKind::Custom}; int precedence{0};
 ConfigurationOverridePolicy override_policy{ConfigurationOverridePolicy::Overrideable};
 bool matched_scope{false},supplied_value{false},selected{false}; std::string reason;
};
struct ConfigurationResolution {
 ConfigurationValue value; std::string source; std::uint64_t schema_revision{0},policy_revision{0},context_revision{0};
 ConfigurationLayerKind layer_kind{ConfigurationLayerKind::Custom}; int precedence{0}; bool enforced{false};
 std::vector<ConfigurationLayerDecision> decision_trace;
};
class ConfigurationResolver {
 struct LayerEntry;
 mutable std::mutex mutex_;
 std::vector<LayerEntry> layers_;
 std::uint64_t policy_revision_{0};
 bool AddLayerInternal(std::shared_ptr<const ConfigurationProvider>,ConfigurationLayerKind,int,
  ConfigurationOverridePolicy,std::string);
 std::optional<ConfigurationResolution> ResolveWithProvenance(const std::string&,
  const ConfigurationContext&,std::uint64_t) const;
 friend class ConfigurationService;
public:
 ConfigurationResolver();
 ~ConfigurationResolver();
 ConfigurationResolver(const ConfigurationResolver&)=delete;
 ConfigurationResolver& operator=(const ConfigurationResolver&)=delete;
 bool AddLayer(std::shared_ptr<const ConfigurationProvider>,ConfigurationLayerKind,std::string scope="global",
  ConfigurationOverridePolicy policy=ConfigurationOverridePolicy::Overrideable);
 bool AddLayer(std::shared_ptr<const ConfigurationProvider>,int priority=0,std::string scope="global");
 bool RemoveLayer(const std::string& id);
 std::uint64_t Revision() const;
 std::size_t LayerCount() const;
};
}
