#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
namespace GPlatform::Events {
enum class EventStatus {Delivered,Accepted,AcceptedQueued,Stored,NoSubscribers,Rejected,QueueFull,QueueTimeout,Stopped,ValidationFailed,SchemaIncompatible,MiddlewareRejected,ListenerFailed,Unauthorized,StorageFailed,Cancelled,TransportFailed,ConsumerOverloaded};
struct EventResult {EventStatus status=EventStatus::Delivered;std::size_t delivered=0;std::string message;std::uint64_t sequence=0;
 bool Accepted()const noexcept{return status==EventStatus::Delivered||status==EventStatus::Accepted||status==EventStatus::AcceptedQueued||status==EventStatus::Stored||status==EventStatus::NoSubscribers;}
 explicit operator bool()const noexcept{return Accepted();}
 static EventResult Failure(EventStatus s,std::string m){return{s,0,std::move(m),0};}};
}