#include "Engine/Events/EventBus.hpp"
namespace Engine {std::size_t EventBus::subscriber_count()const{std::lock_guard lock(mutex_);std::size_t n=0;for(auto& [_,v]:entries_)n+=v.size();return n;}}
