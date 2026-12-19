#pragma once
#include "ConfigurationProvider.hpp"
#include "ConfigurationPath.hpp"
#include <algorithm>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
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
 struct LayerEntry {std::string identity,scope;int precedence{};ConfigurationLayerKind kind{ConfigurationLayerKind::Custom};
  ConfigurationOverridePolicy policy{ConfigurationOverridePolicy::Overrideable};std::shared_ptr<const ConfigurationProvider> provider;};
 mutable std::mutex mutex_;std::vector<LayerEntry> layers_;std::uint64_t policy_revision_{0};
 static bool MatchesScope(const std::string& key,const std::string& scope){
  return scope=="global"||key==scope||(key.size()>scope.size()&&key.compare(0,scope.size(),scope)==0&&key[scope.size()]=='.');}
 bool AddLayerInternal(std::shared_ptr<const ConfigurationProvider> p,ConfigurationLayerKind kind,int precedence,
  ConfigurationOverridePolicy policy,std::string scope){
  if(!p||scope.empty()||(scope!="global"&&!ConfigurationPath::Parse(scope)))return false;
  const auto identity=p->SourceName();if(identity.empty()||identity.find_first_not_of(" \t\r\n")==std::string::npos)return false;
  std::lock_guard lock(mutex_);if(std::any_of(layers_.begin(),layers_.end(),[&](const LayerEntry&e){return e.identity==identity;}))return false;
  layers_.push_back({identity,std::move(scope),precedence,kind,policy,std::move(p)});++policy_revision_;
  std::stable_sort(layers_.begin(),layers_.end(),[](const LayerEntry&a,const LayerEntry&b){
   if(a.precedence!=b.precedence)return a.precedence<b.precedence;return a.identity<b.identity;});return true;
 }
public:
 ConfigurationResolver()=default;ConfigurationResolver(const ConfigurationResolver&)=delete;
 ConfigurationResolver& operator=(const ConfigurationResolver&)=delete;
 bool AddLayer(std::shared_ptr<const ConfigurationProvider> p,ConfigurationLayerKind k,std::string scope="global",
  ConfigurationOverridePolicy policy=ConfigurationOverridePolicy::Overrideable){
  return AddLayerInternal(std::move(p),k,ConfigurationLayerPrecedence(k),policy,std::move(scope));}
 bool AddLayer(std::shared_ptr<const ConfigurationProvider> p,int priority=0,std::string scope="global"){
  return AddLayerInternal(std::move(p),ConfigurationLayerKind::Custom,priority,ConfigurationOverridePolicy::Overrideable,std::move(scope));}
 bool RemoveLayer(const std::string& id){if(id.empty())return false;std::shared_ptr<const ConfigurationProvider> retired;
  {std::lock_guard lock(mutex_);auto it=std::find_if(layers_.begin(),layers_.end(),[&](const LayerEntry&e){return e.identity==id;});
   if(it==layers_.end())return false;retired=std::move(it->provider);layers_.erase(it);++policy_revision_;}retired.reset();return true;}
 std::uint64_t Revision()const{std::lock_guard lock(mutex_);return policy_revision_;}
 std::size_t LayerCount()const{std::lock_guard lock(mutex_);return layers_.size();}
private:
 friend class ConfigurationService;
 std::optional<ConfigurationResolution> ResolveWithProvenance(const std::string& key,const ConfigurationContext& context,
  std::uint64_t contextRevision)const{
  std::vector<LayerEntry> snapshot;std::uint64_t revision{};{std::lock_guard lock(mutex_);snapshot=layers_;revision=policy_revision_;}
  struct Candidate{ConfigurationValue value;const LayerEntry* layer;};std::vector<Candidate> candidates;
  std::vector<ConfigurationLayerDecision> trace;trace.reserve(snapshot.size());
  for(auto it=snapshot.rbegin();it!=snapshot.rend();++it){ConfigurationLayerDecision d;d.identity=it->identity;d.kind=it->kind;
   d.precedence=it->precedence;d.override_policy=it->policy;d.matched_scope=MatchesScope(key,it->scope);
   if(!d.matched_scope)d.reason="scope_mismatch";else{auto v=it->provider->Get(key,context);d.supplied_value=v.has_value();
    d.reason=v?"candidate":"no_value_for_context";if(v)candidates.push_back({std::move(*v),&*it});}trace.push_back(std::move(d));}
  if(candidates.empty())return std::nullopt;auto selected=candidates.end();
  for(auto it=candidates.begin();it!=candidates.end();++it)if(it->layer->policy==ConfigurationOverridePolicy::Enforced)
   if(selected==candidates.end()||it->layer->precedence>selected->layer->precedence||
    (it->layer->precedence==selected->layer->precedence&&it->layer->identity>selected->layer->identity))selected=it;
  if(selected==candidates.end())selected=std::max_element(candidates.begin(),candidates.end(),[](const Candidate&a,const Candidate&b){
   if(a.layer->precedence!=b.layer->precedence)return a.layer->precedence<b.layer->precedence;return a.layer->identity<b.layer->identity;});
  const auto& winner=*selected->layer;for(auto&d:trace){if(d.identity==winner.identity){d.selected=true;
   d.reason=winner.policy==ConfigurationOverridePolicy::Enforced?"selected_enforced":"selected_highest_precedence";}
   else if(d.supplied_value)d.reason=winner.policy==ConfigurationOverridePolicy::Enforced?"blocked_by_enforced_policy":"overridden_by_higher_precedence";}
  return ConfigurationResolution{std::move(selected->value),"provider:"+winner.identity,0,revision,contextRevision,
   winner.kind,winner.precedence,winner.policy==ConfigurationOverridePolicy::Enforced,std::move(trace)};
 }
};
}
