#pragma once
#include "DeadLetterQueue.hpp"
#include "EventDeadLetterStore.hpp"
#include "EventResult.hpp"
#include <string>
#include <vector>
namespace GPlatform::Events {class EventFailureHandler final{public:explicit EventFailureHandler(DeadLetterQueue&q)noexcept:memory_(&q){}explicit EventFailureHandler(EventDeadLetterStore&q)noexcept:persistent_(&q){}bool Handle(EventId,std::string,const EventResult&,std::uint32_t,std::vector<std::byte>payload={})const;private:DeadLetterQueue*memory_=nullptr;EventDeadLetterStore*persistent_=nullptr;};}