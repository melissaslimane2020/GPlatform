#pragma once
#include "DeadLetterQueue.hpp"
#include "EventResult.hpp"
#include <string>
namespace GPlatform::Events {
class EventFailureHandler final {
public:
 explicit EventFailureHandler(DeadLetterQueue& store) noexcept : store_(store) {}
 bool Handle(EventId id, std::string type, const EventResult& result,
             std::uint32_t attempts) const;
private:
 DeadLetterQueue& store_;
};
} // namespace GPlatform::Events
