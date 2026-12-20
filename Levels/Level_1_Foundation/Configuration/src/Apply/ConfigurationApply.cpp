#include "GPlatform/Configuration/ConfigurationApply.hpp"
#include <algorithm>
#include <functional>
#include <utility>
namespace GPlatform::Configuration {
ConfigurationApplyTicket::ConfigurationApplyTicket(ConfigurationApplyChangeSet changeSet,std::vector<std::shared_ptr<ConfigurationApplyConsumer>> staged):change_set_(std::move(changeSet)),staged_(std::move(staged)){}
ConfigurationApplyTicket::ConfigurationApplyTicket(ConfigurationApplyTicket&& other)noexcept:change_set_(std::move(other.change_set_)),staged_(std::move(other.staged_)),committed_(std::exchange(other.committed_,true)){}
ConfigurationApplyTicket::~ConfigurationApplyTicket(){Rollback();}
void ConfigurationApplyTicket::Commit()noexcept{if(committed_)return;for(const auto&c:staged_)c->Commit(change_set_);committed_=true;}
void ConfigurationApplyTicket::Rollback()noexcept{if(committed_)return;for(auto it=staged_.rbegin();it!=staged_.rend();++it)(*it)->Rollback(change_set_);committed_=true;}
ConfigurationResult<std::vector<std::shared_ptr<ConfigurationApplyConsumer>>> ConfigurationApplyCoordinator::OrderedConsumers()const{
 std::map<std::string,std::shared_ptr<ConfigurationApplyConsumer>,std::less<>> snapshot;{std::lock_guard lock(mutex_);snapshot=consumers_;}
 std::vector<std::shared_ptr<ConfigurationApplyConsumer>> ordered;std::map<std::string,unsigned char,std::less<>> marks;
 std::function<bool(const std::string&)> visit=[&](const std::string&id){const auto found=snapshot.find(id);if(found==snapshot.end())return false;auto&mark=marks[id];if(mark==1)return false;if(mark==2)return true;mark=1;
  for(const auto&dep:found->second->Dependencies())if(snapshot.find(dep)==snapshot.end()||!visit(dep))return false;mark=2;ordered.push_back(found->second);return true;};
 for(const auto&[id,consumer]:snapshot){(void)consumer;if(!visit(id))return ConfigurationResult<std::vector<std::shared_ptr<ConfigurationApplyConsumer>>>::Failure(ConfigurationErrorCode::ValidationFailed,"Apply consumer dependency is missing or cyclic",id);}return ordered;}
void ConfigurationApplyCoordinator::StoreResult(ConfigurationApplyResult result){std::lock_guard lock(mutex_);last_result_=std::move(result);}
ConfigurationResult<void> ConfigurationApplyCoordinator::Register(std::shared_ptr<ConfigurationApplyConsumer> consumer){
 if(!consumer||consumer->Id().empty())return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"Apply consumer requires a stable non-empty ID");
 const auto id=consumer->Id();std::lock_guard lock(mutex_);if(!consumers_.emplace(id,std::move(consumer)).second)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Conflict,"Apply consumer ID is already registered");return {};}
bool ConfigurationApplyCoordinator::Unregister(const std::string&id){std::lock_guard lock(mutex_);return consumers_.erase(id)!=0;}
ConfigurationResult<ConfigurationApplyTicket> ConfigurationApplyCoordinator::Stage(const ConfigurationApplyChangeSet&changeSet){
 auto ordered=OrderedConsumers();if(!ordered){ConfigurationApplyResult failed;failed.target_revision=changeSet.target_revision;failed.consumers.push_back({"",ConfigurationApplyState::Rejected,"missing_or_cyclic_dependency"});StoreResult(std::move(failed));return ordered.Error();}
 std::vector<std::shared_ptr<ConfigurationApplyConsumer>> staged;ConfigurationApplyResult result;result.target_revision=changeSet.target_revision;
 for(const auto&consumer:ordered.Value()){const auto timeout=std::max(consumer->Timeout(),std::chrono::milliseconds::zero());const auto deadline=ConfigurationApplyConsumer::Clock::now()+timeout;const ConfigurationApplyCancellationToken token(deadline);
  auto prepared=consumer->PrepareWithCancellation(changeSet,deadline,token);if(prepared.consumer_id.empty())prepared.consumer_id=consumer->Id();
  if(prepared.state!=ConfigurationApplyState::Applied||ConfigurationApplyConsumer::Clock::now()>deadline){if(ConfigurationApplyConsumer::Clock::now()>deadline)prepared.state=ConfigurationApplyState::TimedOut;prepared.reason=prepared.state==ConfigurationApplyState::TimedOut?"prepare_cooperative_deadline_exceeded":"prepare_not_applied";
   result.consumers.push_back(prepared);consumer->Rollback(changeSet);for(auto it=staged.rbegin();it!=staged.rend();++it)(*it)->Rollback(changeSet);StoreResult(std::move(result));
   return ConfigurationResult<ConfigurationApplyTicket>::Failure(prepared.state==ConfigurationApplyState::RequiresReload||prepared.state==ConfigurationApplyState::RequiresRestart?ConfigurationErrorCode::Unsupported:ConfigurationErrorCode::ValidationFailed,"Configuration apply preparation did not complete for consumer "+consumer->Id());}
  auto applied=consumer->ApplyWithCancellation(changeSet,deadline,token);if(applied.consumer_id.empty())applied.consumer_id=consumer->Id();
  if(applied.state!=ConfigurationApplyState::Applied||ConfigurationApplyConsumer::Clock::now()>deadline){if(ConfigurationApplyConsumer::Clock::now()>deadline)applied.state=ConfigurationApplyState::TimedOut;applied.reason=applied.state==ConfigurationApplyState::TimedOut?"apply_cooperative_deadline_exceeded":"apply_not_applied";
   result.consumers.push_back(applied);consumer->Rollback(changeSet);for(auto it=staged.rbegin();it!=staged.rend();++it)(*it)->Rollback(changeSet);StoreResult(std::move(result));
   return ConfigurationResult<ConfigurationApplyTicket>::Failure(applied.state==ConfigurationApplyState::RequiresReload||applied.state==ConfigurationApplyState::RequiresRestart?ConfigurationErrorCode::Unsupported:ConfigurationErrorCode::ValidationFailed,"Configuration apply did not complete for consumer "+consumer->Id());}
  result.consumers.push_back({consumer->Id(),ConfigurationApplyState::Applied,{}});staged.push_back(consumer);}
 StoreResult(std::move(result));return ConfigurationApplyTicket(changeSet,std::move(staged));}
ConfigurationApplyResult ConfigurationApplyCoordinator::LastResult()const{std::lock_guard lock(mutex_);return last_result_;}
}
