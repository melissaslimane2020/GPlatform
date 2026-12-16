#pragma once
#include "EventMiddleware.hpp"
#include <mutex>
#include <vector>
#include <stdexcept>
namespace GPlatform::Events {class EventMiddlewarePipeline final{public:void Add(EventMiddleware);void Clear();EventResult Execute(const EventContext&,const EventNext&)const;private:mutable std::mutex mutex_;std::vector<EventMiddleware> stages_;};}
