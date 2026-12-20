#pragma once
#include <cstddef>
#include <string>
#include <utility>
namespace GPlatform::Events {
enum class EventStatus{Delivered,AcceptedQueued,NoSubscribers,Rejected,QueueFull,Stopped,ValidationFailed,MiddlewareRejected,ListenerFailed};
struct EventResult{
 EventStatus status=EventStatus::Delivered;std::size_t delivered=0;std::string message;
 bool Accepted()const noexcept{return status==EventStatus::Delivered||status==EventStatus::AcceptedQueued||status==EventStatus::NoSubscribers;}
 explicit operator bool()const noexcept{return Accepted();}
 static EventResult Failure(EventStatus s,std::string m){return{s,0,std::move(m)};}
};
} // namespace GPlatform::Events
