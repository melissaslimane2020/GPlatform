#pragma once
#include "EventId.hpp"
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>
namespace GPlatform::Events {struct DeadLetter{EventId id;std::string type,reason;std::uint32_t attempts=0;std::chrono::system_clock::time_point failedAt=std::chrono::system_clock::now();std::vector<std::byte>payload;};class DeadLetterQueue final{public:explicit DeadLetterQueue(std::size_t c=1024):capacity_(c){}bool Push(DeadLetter);std::vector<DeadLetter>Snapshot()const;bool Erase(EventId);std::size_t Size()const noexcept;private:mutable std::mutex m_;std::vector<DeadLetter>items_;std::size_t capacity_;};}