#pragma once
#include "EventContext.hpp"
#include "EventSchema.hpp"
#include <type_traits>
#include <utility>
namespace GPlatform::Events {
template<EventType T>struct Event final{T payload;EventContext context;};
template<class T>requires EventType<std::decay_t<T>>
Event<std::decay_t<T>> MakeEvent(T&&payload,EventContext context={}){return{std::forward<T>(payload),std::move(context)};}
}
