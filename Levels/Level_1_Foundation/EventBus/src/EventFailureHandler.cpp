#include "GPlatform/Events/EventFailureHandler.hpp"
#include <utility>
namespace GPlatform::Events {
bool EventFailureHandler::Handle(EventId id, std::string type,
                                 const EventResult& result,
                                 std::uint32_t attempts) const {
    if (result.Accepted()) return false;
    return store_.Push(DeadLetter{id, std::move(type), result.message,
                                  attempts, std::chrono::system_clock::now()});
}
} // namespace GPlatform::Events
