#include "GPlatform/Events/EventFailureHandler.hpp"
#include <utility>
namespace GPlatform::Events {
bool EventFailureHandler::Handle(EventId id,std::string type,const EventResult& result,std::uint32_t attempts)const{
 if(result.Accepted())return false;
 DeadLetter letter{id,std::move(type),result.message,attempts,std::chrono::system_clock::now()};
 if(persistent_)return persistent_->Put(std::move(letter));
 return memory_&&memory_->Push(std::move(letter));
}
} // namespace GPlatform::Events
