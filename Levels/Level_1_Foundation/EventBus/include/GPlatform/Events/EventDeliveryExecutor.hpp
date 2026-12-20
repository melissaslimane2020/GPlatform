#pragma once
#include "EventFailureHandler.hpp"
#include "EventRetryPolicy.hpp"
#include "EventRetryScheduler.hpp"
#include <functional>
#include <memory>
#include <string>
#include <vector>
namespace GPlatform::Events {struct EventDeliveryReceipt{RetryTaskId taskId=0;EventId eventId{};std::uint32_t attemptsScheduled=0;};class EventDeliveryExecutor final{public:using Delivery=std::function<EventResult()>;using Completion=std::function<void(const EventResult&,std::uint32_t)>;explicit EventDeliveryExecutor(EventFailureHandler&f)noexcept:failures_(f),scheduler_(std::make_shared<EventRetryScheduler>()){}EventDeliveryExecutor(const EventDeliveryExecutor&)=delete;EventDeliveryExecutor&operator=(const EventDeliveryExecutor&)=delete;~EventDeliveryExecutor(){Shutdown();}EventDeliveryReceipt Submit(EventId,std::string,Delivery,EventRetryPolicy,Completion={},std::vector<std::byte>payload={});void Shutdown()noexcept{if(scheduler_)scheduler_->Shutdown(false);}EventRetrySchedulerSnapshot Snapshot()const noexcept{return scheduler_?scheduler_->Snapshot():EventRetrySchedulerSnapshot{};}private:EventFailureHandler&failures_;std::shared_ptr<EventRetryScheduler>scheduler_;};}