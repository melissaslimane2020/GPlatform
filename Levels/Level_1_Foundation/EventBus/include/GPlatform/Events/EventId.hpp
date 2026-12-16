#pragma once
#include <atomic>
#include <cstdint>
#include <limits>
#include <stdexcept>
namespace GPlatform::Events {
struct EventId{std::uint64_t value=0;explicit operator bool()const noexcept{return value!=0;}friend bool operator==(EventId,EventId)=default;};
inline EventId NextEventId(){static std::atomic<std::uint64_t>next{1};auto current=next.load(std::memory_order_relaxed);for(;;){if(current==0||current==std::numeric_limits<std::uint64_t>::max())throw std::overflow_error("Event ID space exhausted");if(next.compare_exchange_weak(current,current+1,std::memory_order_relaxed,std::memory_order_relaxed))return{current};}}
}
