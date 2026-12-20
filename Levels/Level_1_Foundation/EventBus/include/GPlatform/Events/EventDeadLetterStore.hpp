#pragma once
#include "DeadLetterQueue.hpp"
#include "EventJournal.hpp"
#include <chrono>
#include <filesystem>
#include <functional>
#include <mutex>
#include <vector>
namespace GPlatform::Events {struct DeadLetterStoreMetrics{JournalStorageMetrics journal;std::size_t activeRecords=0;std::int64_t oldestRecordAgeMs=0;};class EventDeadLetterStore final{public:explicit EventDeadLetterStore(std::filesystem::path);bool Put(DeadLetter);bool Erase(EventId);bool Retry(EventId,const std::function<bool(const DeadLetter&)>&);std::vector<DeadLetter>Snapshot()const;std::size_t Size()const noexcept;
bool ApplyRetention(const std::filesystem::path&backupPath,std::chrono::hours maxAge,std::size_t maxEntries,std::chrono::system_clock::time_point now,std::string&error);
bool Compact(const std::filesystem::path&backupPath,std::string&error);
bool RestoreBackup(const std::filesystem::path&backupPath,std::string&error);
JournalStorageMetrics StorageMetrics()const noexcept;DeadLetterStoreMetrics Metrics()const noexcept;private:bool Load();mutable std::mutex mutex_;EventJournal journal_;std::vector<DeadLetter>letters_;};}