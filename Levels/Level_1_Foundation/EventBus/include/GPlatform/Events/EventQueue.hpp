#pragma once
#include "EventQueuePolicy.hpp"
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
namespace GPlatform::Events {class EventQueue final{public:explicit EventQueue(EventQueuePolicy={});bool Push(std::function<void()>);bool WaitPop(std::function<void()>&);void Close(bool drain=true)noexcept;std::size_t Size()const noexcept;private:mutable std::mutex mutex_;std::condition_variable ready_,space_;std::deque<std::function<void()>>tasks_;EventQueuePolicy policy_;bool closed_=false;};}
