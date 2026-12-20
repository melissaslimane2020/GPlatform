#pragma once
#include "EventContext.hpp"
#include <algorithm>
#include <cstdint>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <typeindex>
#include <unordered_map>
#include <vector>
#include <utility>
#include <tuple>
namespace GPlatform::Events {
struct EventRouteRule {
 std::uint64_t version=1;
 std::string channel,tenantId,workspaceId,projectId,partitionPrefix;
 std::uint32_t minSchemaVersion=0,maxSchemaVersion=0;
 std::vector<std::string> allowedFields;
 bool Matches(const EventContext&c)const noexcept {
  return !channel.empty()&&channel==c.channel&&(tenantId.empty()||tenantId==c.tenantId)&&
   (workspaceId.empty()||workspaceId==c.workspaceId)&&(projectId.empty()||projectId==c.projectId)&&
   (partitionPrefix.empty()||c.partitionKey.starts_with(partitionPrefix))&&
   (!minSchemaVersion||c.schemaVersion>=minSchemaVersion)&&(!maxSchemaVersion||c.schemaVersion<=maxSchemaVersion);
 }
};
struct EventRouteDecision{bool allowed=false;std::uint64_t ruleVersion=0;std::string reason;};
class EventRouter final {
public:
 void Add(std::type_index type,std::string channel){
  if(channel.empty()||channel.size()>256||channel.find(char{})!=std::string::npos)throw std::invalid_argument("Invalid event channel");
  std::scoped_lock lock(mutex_);auto&v=routes_[type];if(std::find(v.begin(),v.end(),channel)==v.end())v.push_back(std::move(channel));
 }
 bool AddRule(std::type_index type,EventRouteRule rule){
  if(rule.channel.empty()||rule.channel.size()>256||rule.channel.find(char{})!=std::string::npos||!rule.version||(rule.tenantId.size()>256||rule.workspaceId.size()>256||rule.projectId.size()>256||rule.partitionPrefix.size()>512)||rule.tenantId.find(char{})!=std::string::npos||rule.workspaceId.find(char{})!=std::string::npos||rule.projectId.find(char{})!=std::string::npos||rule.partitionPrefix.find(char{})!=std::string::npos)||(rule.minSchemaVersion&&rule.maxSchemaVersion&&rule.minSchemaVersion>rule.maxSchemaVersion)||rule.allowedFields.size()>4096)return false;
  std::size_t fieldBytes=0;for(std::size_t i=0;i<rule.allowedFields.size();++i){const auto&field=rule.allowedFields[i];if(field.empty()||field.size()>65535||field.find(char{})!=std::string::npos||field.size()>1024u*1024u-fieldBytes)return false;fieldBytes+=field.size();for(std::size_t j=0;j<i;++j)if(field==rule.allowedFields[j])return false;}
  std::scoped_lock lock(mutex_);auto active=activeRuleVersion_.find(type);if(active!=activeRuleVersion_.end()&&rule.version<active->second)return false;auto&v=rules_[type];
  auto i=std::find_if(v.begin(),v.end(),[&](const auto&r){return r.version==rule.version&&r.channel==rule.channel&&r.tenantId==rule.tenantId&&r.workspaceId==rule.workspaceId&&r.projectId==rule.projectId&&r.partitionPrefix==rule.partitionPrefix&&r.minSchemaVersion==rule.minSchemaVersion&&r.maxSchemaVersion==rule.maxSchemaVersion&&r.allowedFields==rule.allowedFields;});
  if(i!=v.end())return false;const auto version=rule.version;v.push_back(std::move(rule));activeRuleVersion_[type]=std::max(activeRuleVersion_[type],version);return true;
 }
 bool RemoveRule(std::type_index type,std::uint64_t version){
  std::scoped_lock lock(mutex_);auto i=rules_.find(type);if(i==rules_.end())return false;
  auto&v=i->second;const auto old=v.size();std::erase_if(v,[&](const auto&r){return r.version==version;});const bool changed=v.size()!=old;if(v.empty()){rules_.erase(i);activeRuleVersion_.erase(type);}return changed;
 }
 void SetAllowUnregisteredLocal(bool allow)noexcept{std::scoped_lock lock(mutex_);allowUnregisteredLocal_=allow;}
 bool Remove(std::type_index type,std::string_view channel){
  std::scoped_lock lock(mutex_);auto i=routes_.find(type);if(i==routes_.end())return false;
  auto&v=i->second;auto p=std::find(v.begin(),v.end(),channel);if(p==v.end())return false;v.erase(p);if(v.empty())routes_.erase(i);return true;
 }
 bool HasRoutes(std::type_index type)const{std::scoped_lock lock(mutex_);auto i=routes_.find(type);auto r=rules_.find(type);return(i!=routes_.end()&&!i->second.empty())||(r!=rules_.end()&&!r->second.empty());}
 EventRouteDecision Explain(std::type_index type,const EventContext&context,bool requireExplicit=false,const std::vector<std::string>&schemaFields={},bool checkFields=false)const{
  requireExplicit=requireExplicit||static_cast<unsigned>(context.classification)>=static_cast<unsigned>(DataClassification::Confidential);
  std::scoped_lock lock(mutex_);auto r=rules_.find(type);
  if(r!=rules_.end()){
   auto active=activeRuleVersion_.find(type);if(active==activeRuleVersion_.end())return{false,0,"scoped route policy has no active version"};
   std::tuple<std::size_t,std::size_t,std::size_t> bestSpecificity{};bool matched=false,allowed=false,tied=false;
   for(const auto&rule:r->second){
    if(rule.version!=active->second||!rule.Matches(context))continue;
    if(requireExplicit&&(context.tenantId.empty()||rule.tenantId.empty()))continue;
    const auto specificity=std::tuple{
      static_cast<std::size_t>(!rule.tenantId.empty())+static_cast<std::size_t>(!rule.workspaceId.empty())+static_cast<std::size_t>(!rule.projectId.empty())+static_cast<std::size_t>(!rule.partitionPrefix.empty()),
      rule.partitionPrefix.size(),
      static_cast<std::size_t>(rule.minSchemaVersion!=0)+static_cast<std::size_t>(rule.maxSchemaVersion!=0)};
    const bool fieldsAllowed=!checkFields||schemaFields.empty()||(!rule.allowedFields.empty()&&
      std::all_of(schemaFields.begin(),schemaFields.end(),[&](const auto&field){return std::find(rule.allowedFields.begin(),rule.allowedFields.end(),field)!=rule.allowedFields.end();}));
    if(!matched||specificity>bestSpecificity){matched=true;bestSpecificity=specificity;allowed=fieldsAllowed;tied=false;}
    else if(specificity==bestSpecificity){tied=true;allowed=allowed&&fieldsAllowed;}
   }
   if(!matched)return{false,active->second,"no active route matches channel and scope"};
   if(!allowed)return{false,active->second,"most-specific matching route excludes one or more schema fields"};
   return{true,active->second,tied?"all equally specific matching route rules permit the schema fields":"matched most-specific scoped route policy"};
  }
  auto i=routes_.find(type);if(i!=routes_.end()){if(requireExplicit)return{false,0,"distributed or sensitive delivery requires a versioned tenant-scoped route rule"};
   const bool allowed=!context.channel.empty()&&std::find(i->second.begin(),i->second.end(),context.channel)!=i->second.end();
   return{allowed,0,allowed?"matched legacy channel route":"channel is not registered for event type"};
  }
  if(!requireExplicit&&allowUnregisteredLocal_)return{true,0,"allowed by local unregistered-route fallback"};
  return{false,0,"no explicit route is registered"};
 }
 bool Allows(std::type_index type,std::string_view channel)const{
  std::scoped_lock lock(mutex_);if(rules_.contains(type))return false;auto i=routes_.find(type);if(i==routes_.end())return allowUnregisteredLocal_;
  return !channel.empty()&&std::find(i->second.begin(),i->second.end(),channel)!=i->second.end();
 }
 bool Allows(std::type_index type,const EventContext&context,bool requireExplicit=false)const{return Explain(type,context,requireExplicit).allowed;}
 std::vector<std::string> Routes(std::type_index type)const{std::scoped_lock lock(mutex_);auto i=routes_.find(type);return i==routes_.end()?std::vector<std::string>{}:i->second;}
 std::vector<EventRouteRule> Rules(std::type_index type)const{std::scoped_lock lock(mutex_);auto i=rules_.find(type);return i==rules_.end()?std::vector<EventRouteRule>{}:i->second;}
 bool AllowsFields(std::type_index type,const EventContext&context,const std::vector<std::string>&schemaFields)const{return Explain(type,context,false,schemaFields,true).allowed;}
private:
 mutable std::mutex mutex_;bool allowUnregisteredLocal_=false;
 std::unordered_map<std::type_index,std::vector<std::string>>routes_;
 std::unordered_map<std::type_index,std::vector<EventRouteRule>>rules_;std::unordered_map<std::type_index,std::uint64_t>activeRuleVersion_;
};
} // namespace GPlatform::Events
