#pragma once
#include "ConfigurationResult.hpp"
#include "ConfigurationSnapshot.hpp"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>
namespace GPlatform::Configuration {
enum class ConfigurationApplyState { Pending, Applied, Rejected, RequiresReload, RequiresRestart, TimedOut };
struct ConfigurationApplyConsumerResult { std::string consumer_id; ConfigurationApplyState state{ConfigurationApplyState::Pending}; std::string reason; };
struct ConfigurationApplyResult { std::uint64_t target_revision{}; std::vector<ConfigurationApplyConsumerResult> consumers;
 bool Complete() const noexcept { return std::all_of(consumers.begin(),consumers.end(),[](const auto& item){return item.state==ConfigurationApplyState::Applied;}); }};
struct ConfigurationApplyChangeSet { ConfigurationSnapshot before; ConfigurationSnapshot proposed; std::vector<std::string> changed_keys; std::uint64_t before_revision{}; std::uint64_t target_revision{}; };
class ConfigurationApplyCancellationToken { public: using Clock=std::chrono::steady_clock;
 explicit ConfigurationApplyCancellationToken(Clock::time_point deadline)noexcept:deadline_(deadline){}
 bool StopRequested()const noexcept{return Clock::now()>=deadline_;} Clock::time_point Deadline()const noexcept{return deadline_;}
 Clock::duration Remaining()const noexcept{const auto now=Clock::now();return now>=deadline_?Clock::duration::zero():deadline_-now;}
 private:Clock::time_point deadline_;};
class ConfigurationApplyConsumer { public:using Clock=std::chrono::steady_clock;virtual ~ConfigurationApplyConsumer()=default;
 virtual std::string Id()const=0;virtual std::vector<std::string> Dependencies()const{return {};}
 virtual std::chrono::milliseconds Timeout()const{return std::chrono::seconds(5);}
 virtual ConfigurationApplyConsumerResult Prepare(const ConfigurationApplyChangeSet&,Clock::time_point)=0;
 virtual ConfigurationApplyConsumerResult Apply(const ConfigurationApplyChangeSet&,Clock::time_point)=0;
 virtual ConfigurationApplyConsumerResult PrepareWithCancellation(const ConfigurationApplyChangeSet& changeSet,Clock::time_point deadline,const ConfigurationApplyCancellationToken& cancellation){
  if(cancellation.StopRequested())return {Id(),ConfigurationApplyState::TimedOut,"deadline_reached_before_prepare"};return Prepare(changeSet,deadline);}
 virtual ConfigurationApplyConsumerResult ApplyWithCancellation(const ConfigurationApplyChangeSet& changeSet,Clock::time_point deadline,const ConfigurationApplyCancellationToken& cancellation){
  if(cancellation.StopRequested())return {Id(),ConfigurationApplyState::TimedOut,"deadline_reached_before_apply"};return Apply(changeSet,deadline);}
 virtual void Commit(const ConfigurationApplyChangeSet&)noexcept=0;virtual void Rollback(const ConfigurationApplyChangeSet&)noexcept=0;};
class ConfigurationApplyTicket { ConfigurationApplyChangeSet change_set_;std::vector<std::shared_ptr<ConfigurationApplyConsumer>> staged_;bool committed_{false};
 public:ConfigurationApplyTicket(ConfigurationApplyChangeSet,std::vector<std::shared_ptr<ConfigurationApplyConsumer>>);
 ConfigurationApplyTicket(const ConfigurationApplyTicket&)=delete;ConfigurationApplyTicket& operator=(const ConfigurationApplyTicket&)=delete;
 ConfigurationApplyTicket(ConfigurationApplyTicket&&)noexcept;ConfigurationApplyTicket& operator=(ConfigurationApplyTicket&&)=delete;
 ~ConfigurationApplyTicket();void Commit()noexcept;void Rollback()noexcept;};
class ConfigurationApplyCoordinator { mutable std::mutex mutex_;std::map<std::string,std::shared_ptr<ConfigurationApplyConsumer>,std::less<>> consumers_;ConfigurationApplyResult last_result_;
 ConfigurationResult<std::vector<std::shared_ptr<ConfigurationApplyConsumer>>> OrderedConsumers()const;void StoreResult(ConfigurationApplyResult);
 public:ConfigurationApplyCoordinator()=default;ConfigurationResult<void> Register(std::shared_ptr<ConfigurationApplyConsumer>);
 bool Unregister(const std::string&);ConfigurationResult<ConfigurationApplyTicket> Stage(const ConfigurationApplyChangeSet&);ConfigurationApplyResult LastResult()const;};
}
