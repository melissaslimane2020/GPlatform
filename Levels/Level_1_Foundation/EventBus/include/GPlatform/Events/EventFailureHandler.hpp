#pragma once
#include "DeadLetterQueue.hpp"
#include "EventDeadLetterStore.hpp"
#include "EventResult.hpp"
#include <string>
namespace GPlatform::Events {
class EventFailureHandler final {
public:
 explicit EventFailureHandler(DeadLetterQueue& store) noexcept : memory_(&store) {}
 explicit EventFailureHandler(EventDeadLetterStore& store) noexcept : persistent_(&store) {}
 bool Handle(EventId id,std::string type,const EventResult& result,std::uint32_t attempts)const;
private:
 DeadLetterQueue* memory_=nullptr;
 EventDeadLetterStore* persistent_=nullptr;
};
} // namespace GPlatform::Events
