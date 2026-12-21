#pragma once
#include "EventContext.hpp"
#include "EventJournal.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <span>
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
struct EventRoutePolicyAuditEntry {
 std::string eventType, action;
 std::uint64_t previousVersion=0, activeVersion=0, journalSequence=0;
};

class EventRouter final {
 struct StoredPolicy {
  std::uint64_t activeVersion=0, latestVersion=0;
  std::unordered_map<std::uint64_t,std::vector<EventRouteRule>> versions;
 };
 static bool ValidRule(const EventRouteRule&rule) {
  if(rule.channel.empty()||rule.channel.size()>256||rule.channel.find(char{})!=std::string::npos||!rule.version||
     rule.tenantId.size()>256||rule.workspaceId.size()>256||rule.projectId.size()>256||
     rule.partitionPrefix.size()>512||rule.tenantId.find(char{})!=std::string::npos||
     rule.workspaceId.find(char{})!=std::string::npos||rule.projectId.find(char{})!=std::string::npos||
     rule.partitionPrefix.find(char{})!=std::string::npos||
     (rule.minSchemaVersion&&rule.maxSchemaVersion&&rule.minSchemaVersion>rule.maxSchemaVersion)||
     rule.allowedFields.size()>4096)return false;
  std::size_t bytes=0;
  for(std::size_t i=0;i<rule.allowedFields.size();++i){
   const auto&field=rule.allowedFields[i];
   if(field.empty()||field.size()>65535||field.find(char{})!=std::string::npos||field.size()>1024u*1024u-bytes)return false;
   bytes+=field.size();
   for(std::size_t j=0;j<i;++j)if(field==rule.allowedFields[j])return false;
  }
  return true;
 }
 static void Put(std::vector<std::byte>&out,std::uint64_t value,unsigned count){
  for(unsigned i=0;i<count;++i)out.push_back(static_cast<std::byte>((value>>(i*8))&0xff));
 }
 static bool Get(std::span<const std::byte>in,std::size_t&pos,std::uint64_t&value,unsigned count){
  if(pos>in.size()||count>in.size()-pos)return false;
  value=0;for(unsigned i=0;i<count;++i)value|=static_cast<std::uint64_t>(std::to_integer<unsigned char>(in[pos++]))<<(i*8);
  return true;
 }
 static bool PutString(std::vector<std::byte>&out,const std::string&value){
  if(value.size()>65535)return false;Put(out,value.size(),4);
  for(unsigned char c:value)out.push_back(static_cast<std::byte>(c));return true;
 }
 static bool GetString(std::span<const std::byte>in,std::size_t&pos,std::string&value){
  std::uint64_t size=0;if(!Get(in,pos,size,4)||size>65535||pos>in.size()||size>in.size()-pos)return false;
  value.assign(reinterpret_cast<const char*>(in.data()+pos),static_cast<std::size_t>(size));pos+=static_cast<std::size_t>(size);
  return value.find(char{})==std::string::npos;
 }
 static bool EncodeCommit(const std::string&type,std::uint64_t version,const std::vector<EventRouteRule>&rules,std::vector<std::byte>&out){
  if(!PutString(out,type))return false;Put(out,version,8);Put(out,rules.size(),4);
  for(const auto&r:rules){
   if(!PutString(out,r.channel)||!PutString(out,r.tenantId)||!PutString(out,r.workspaceId)||
      !PutString(out,r.projectId)||!PutString(out,r.partitionPrefix))return false;
   Put(out,r.minSchemaVersion,4);Put(out,r.maxSchemaVersion,4);Put(out,r.allowedFields.size(),4);
   for(const auto&f:r.allowedFields)if(!PutString(out,f))return false;
   if(out.size()>EventJournal::MaxRecordPayloadBytes)return false;
  }
  return out.size()<=EventJournal::MaxRecordPayloadBytes;
 }
 static bool DecodeCommit(std::span<const std::byte>in,std::string&type,std::uint64_t&version,std::vector<EventRouteRule>&rules){
  std::size_t p=0;std::uint64_t count=0;
  if(!GetString(in,p,type)||type.empty()||!Get(in,p,version,8)||!version||!Get(in,p,count,4)||!count||count>65536)return false;
  rules.clear();rules.reserve(static_cast<std::size_t>(count));
  for(std::uint64_t i=0;i<count;++i){
   EventRouteRule r;r.version=version;std::uint64_t min=0,max=0,fields=0;
   if(!GetString(in,p,r.channel)||!GetString(in,p,r.tenantId)||!GetString(in,p,r.workspaceId)||
      !GetString(in,p,r.projectId)||!GetString(in,p,r.partitionPrefix)||
      !Get(in,p,min,4)||!Get(in,p,max,4)||!Get(in,p,fields,4)||fields>4096)return false;
   r.minSchemaVersion=static_cast<std::uint32_t>(min);r.maxSchemaVersion=static_cast<std::uint32_t>(max);
   for(std::uint64_t j=0;j<fields;++j){std::string f;if(!GetString(in,p,f))return false;r.allowedFields.push_back(std::move(f));}
   if(!ValidRule(r))return false;rules.push_back(std::move(r));
  }
  return p==in.size();
 }
 static std::vector<std::byte> EncodeVersionChange(const std::string&type,std::uint64_t expected,std::uint64_t target){
  std::vector<std::byte>out;if(!PutString(out,type))return{};Put(out,expected,8);Put(out,target,8);return out;
 }
 static bool DecodeVersionChange(std::span<const std::byte>in,std::string&type,std::uint64_t&expected,std::uint64_t&target){
  std::size_t p=0;return GetString(in,p,type)&&!type.empty()&&Get(in,p,expected,8)&&Get(in,p,target,8)&&p==in.size();
 }
public:
 // Must complete before EventBus begins accepting sensitive/distributed events.
 bool EnablePersistence(const std::filesystem::path&path,std::string&error){
  if(path.empty()){error="Route policy journal path is empty";return false;}
  std::scoped_lock lock(mutex_);if(policyJournal_){error="Route policy persistence is already enabled";return false;}
  std::unique_ptr<EventJournal>journal;
  try{journal=std::make_unique<EventJournal>(path);}catch(const std::exception&e){error=e.what();return false;}
  std::unordered_map<std::string,StoredPolicy>restored;std::vector<EventRoutePolicyAuditEntry>audit;
  bool valid=true;
  const bool replayed=journal->Replay([&](const JournalRecord&record){
   if(record.type=="RoutePolicyCommit"){
    std::string type;std::uint64_t version=0;std::vector<EventRouteRule>rules;
    if(!DecodeCommit(record.payload,type,version,rules)){error="Invalid persisted route policy commit";valid=false;return false;}
    auto&policy=restored[type];const auto previousVersion=policy.activeVersion;if(version<=policy.latestVersion){error="Persisted route policy versions are not strictly increasing";valid=false;return false;}
    policy.latestVersion=version;policy.activeVersion=version;policy.versions.emplace(version,std::move(rules));
    audit.push_back({type,"commit",previousVersion,version,record.sequence});return true;
   }
   if(record.type=="RoutePolicyRollback"){
    std::string type;std::uint64_t expected=0,target=0;
    if(!DecodeVersionChange(record.payload,type,expected,target)){error="Invalid persisted route policy rollback";valid=false;return false;}
    auto i=restored.find(type);
    if(i==restored.end()||i->second.activeVersion!=expected||target>=expected||!i->second.versions.contains(target)){
     error="Persisted route policy rollback violates version history";valid=false;return false;
    }
    i->second.activeVersion=target;audit.push_back({type,"rollback",expected,target,record.sequence});return true;
   }
   error="Unexpected record in route policy journal";valid=false;return false;
  },error);
  if(!replayed||!valid)return false;
  policyJournal_=std::move(journal);persistedPolicies_=std::move(restored);policyAudit_=std::move(audit);persistenceEnabled_=true;
  return true;
 }
 // Bind the C++ event type to a stable schema/event name and require an exact
 // active version. A missing or mismatched version is a startup failure.
 bool BindPersistentPolicy(std::type_index type,const std::string&stableEventType,std::uint64_t expectedVersion,std::string&error){
  std::scoped_lock lock(mutex_);if(!persistenceEnabled_||!policyJournal_||!policyHealthy_){error="Route policy persistence is not enabled or healthy";return false;}
  if(stableEventType.empty()||stableEventType.size()>512||stableEventType.find(char{})!=std::string::npos||!expectedVersion){error="Invalid persistent route policy identity or version";return false;}
  auto existing=persistentTypes_.find(type);if(existing!=persistentTypes_.end()&&existing->second!=stableEventType){error="Event type is already bound to another persistent policy";return false;}
  auto policy=persistedPolicies_.find(stableEventType);
  if(policy==persistedPolicies_.end()||policy->second.activeVersion!=expectedVersion){error="Persisted route policy version does not match the required bootstrap version";return false;}
  persistentTypes_[type]=stableEventType;rules_[type]=policy->second.versions.at(expectedVersion);activeRuleVersion_[type]=expectedVersion;
  return true;
 }
 // Commits one complete immutable policy version. Partial AddRule calls are
 // deliberately unavailable once persistence is enabled.
 bool CommitPolicy(std::type_index type,const std::string&stableEventType,std::uint64_t version,std::vector<EventRouteRule>rules,std::string&error){
  std::scoped_lock lock(mutex_);if(!persistenceEnabled_||!policyJournal_||!policyHealthy_){error="Route policy persistence is not enabled or healthy";return false;}
  if(stableEventType.empty()||stableEventType.size()>512||stableEventType.find(char{})!=std::string::npos||!version||rules.empty()||rules.size()>65536){error="Invalid route policy identity, version, or rule set";return false;}
  auto binding=persistentTypes_.find(type);if(binding!=persistentTypes_.end()&&binding->second!=stableEventType){error="Event type is bound to another persistent policy";return false;}
  auto&stored=persistedPolicies_[stableEventType];if(version<=stored.latestVersion){error="Policy versions must increase monotonically; use explicit rollback for a controlled reactivation";return false;}
  for(const auto&r:rules)if(r.version!=version||!ValidRule(r)){error="Policy contains an invalid rule or a rule with a different version";return false;}
  std::vector<std::byte>payload;if(!EncodeCommit(stableEventType,version,rules,payload)){error="Could not encode route policy";return false;}
  const auto previousVersion=stored.activeVersion;const auto appendStatus=policyJournal_->AppendDetailed("RoutePolicyCommit",payload);if(appendStatus!=JournalAppendStatus::Committed){policyHealthy_=false;error="Route policy commit was not durably committed; routing is now fail-closed";return false;}
  stored.latestVersion=version;stored.activeVersion=version;stored.versions.emplace(version,rules);
  persistentTypes_[type]=stableEventType;rules_[type]=std::move(rules);activeRuleVersion_[type]=version;
  policyAudit_.push_back({stableEventType,"commit",previousVersion,version,policyJournal_->LastSequence()});return true;
 }
 // Rollback is an explicit, audited activation of a retained version. It never
 // happens as a side effect of loading, deleting rules, or a failed bootstrap.
 bool RollbackPolicy(std::type_index type,const std::string&stableEventType,std::uint64_t targetVersion,std::uint64_t expectedActiveVersion,std::string&error){
  std::scoped_lock lock(mutex_);if(!persistenceEnabled_||!policyJournal_||!policyHealthy_){error="Route policy persistence is not enabled or healthy";return false;}
  auto binding=persistentTypes_.find(type);if(binding==persistentTypes_.end()||binding->second!=stableEventType){error="Persistent event type is not bound to this policy";return false;}
  auto i=persistedPolicies_.find(stableEventType);
  if(i==persistedPolicies_.end()||i->second.activeVersion!=expectedActiveVersion||targetVersion>=expectedActiveVersion||!i->second.versions.contains(targetVersion)){
   error="Rollback target is unavailable or active version changed";return false;
  }
  auto payload=EncodeVersionChange(stableEventType,expectedActiveVersion,targetVersion);
  if(payload.empty()){error="Could not encode policy rollback";return false;}const auto appendStatus=policyJournal_->AppendDetailed("RoutePolicyRollback",payload);if(appendStatus!=JournalAppendStatus::Committed){policyHealthy_=false;error="Policy rollback was not durably committed; routing is now fail-closed";return false;}
  i->second.activeVersion=targetVersion;rules_[type]=i->second.versions.at(targetVersion);activeRuleVersion_[type]=targetVersion;
  policyAudit_.push_back({stableEventType,"rollback",expectedActiveVersion,targetVersion,policyJournal_->LastSequence()});return true;
 }
 bool PersistenceEnabled()const noexcept{std::scoped_lock lock(mutex_);return persistenceEnabled_;}
 bool PersistenceHealthy()const noexcept{std::scoped_lock lock(mutex_);return persistenceEnabled_&&policyHealthy_;}
 std::vector<EventRoutePolicyAuditEntry> PolicyAudit()const{std::scoped_lock lock(mutex_);return policyAudit_;}

 void Add(std::type_index type,std::string channel){
  if(channel.empty()||channel.size()>256||channel.find(char{})!=std::string::npos)throw std::invalid_argument("Invalid event channel");
  std::scoped_lock lock(mutex_);auto&v=routes_[type];if(std::find(v.begin(),v.end(),channel)==v.end())v.push_back(std::move(channel));
 }
 bool AddRule(std::type_index type,EventRouteRule rule){
  if(!ValidRule(rule))return false;
  std::scoped_lock lock(mutex_);if(persistenceEnabled_)return false;
  auto active=activeRuleVersion_.find(type);if(active!=activeRuleVersion_.end()&&rule.version<active->second)return false;auto&v=rules_[type];
  auto i=std::find_if(v.begin(),v.end(),[&](const auto&r){return r.version==rule.version&&r.channel==rule.channel&&r.tenantId==rule.tenantId&&r.workspaceId==rule.workspaceId&&r.projectId==rule.projectId&&r.partitionPrefix==rule.partitionPrefix&&r.minSchemaVersion==rule.minSchemaVersion&&r.maxSchemaVersion==rule.maxSchemaVersion&&r.allowedFields==rule.allowedFields;});
  if(i!=v.end())return false;const auto version=rule.version;v.push_back(std::move(rule));activeRuleVersion_[type]=std::max(activeRuleVersion_[type],version);return true;
 }
 bool RemoveRule(std::type_index type,std::uint64_t version){
  std::scoped_lock lock(mutex_);if(persistenceEnabled_)return false;
  auto i=rules_.find(type);if(i==rules_.end())return false;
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
  std::scoped_lock lock(mutex_);
  if(persistenceEnabled_&&requireExplicit&&!policyHealthy_)return{false,0,"persistent route policy journal is unhealthy; sensitive routing is fail-closed"};
  if(persistenceEnabled_&&requireExplicit&&!persistentTypes_.contains(type))return{false,0,"persistent route policy has not been bootstrapped for this event type"};
  auto r=rules_.find(type);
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
 mutable std::mutex mutex_;bool allowUnregisteredLocal_=false,persistenceEnabled_=false,policyHealthy_=true;
 std::unordered_map<std::type_index,std::vector<std::string>>routes_;
 std::unordered_map<std::type_index,std::vector<EventRouteRule>>rules_;
 std::unordered_map<std::type_index,std::uint64_t>activeRuleVersion_;
 std::unordered_map<std::type_index,std::string>persistentTypes_;
 std::unique_ptr<EventJournal>policyJournal_;
 std::unordered_map<std::string,StoredPolicy>persistedPolicies_;
 std::vector<EventRoutePolicyAuditEntry>policyAudit_;
};
} // namespace GPlatform::Events
