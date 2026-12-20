#pragma once
#include "DeadLetterQueue.hpp"
#include "EventJournal.hpp"
#include <filesystem>
#include <functional>
#include <mutex>
#include <vector>
namespace GPlatform::Events {class EventDeadLetterStore final{public:explicit EventDeadLetterStore(std::filesystem::path);bool Put(DeadLetter);bool Erase(EventId);bool Retry(EventId,const std::function<bool(const DeadLetter&)>&);std::vector<DeadLetter>Snapshot()const;std::size_t Size()const noexcept;private:bool Load();mutable std::mutex mutex_;EventJournal journal_;std::vector<DeadLetter>letters_;};}