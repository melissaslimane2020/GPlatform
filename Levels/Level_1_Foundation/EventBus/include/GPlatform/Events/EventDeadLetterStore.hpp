#pragma once
#include "DeadLetterQueue.hpp"
#include "EventJournal.hpp"
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>
namespace GPlatform::Events {
struct DeadLetterStoreOptions {
 std::size_t maxEntries=4096;
 std::size_t maxPayloadBytes=256u*1024u*1024u;
 std::size_t maxPayloadPerLetter=64u*1024u*1024u;
 std::size_t maxAuditRecords=100000;
 std::chrono::hours retention=std::chrono::hours(24*30);\n DataClassification maxPersistedPayloadClassification=DataClassification::Internal;
};
struct DeadLetterFilter {
 std::string type;
 std::uint32_t minAttempts=0,maxAttempts=0;
 std::chrono::system_clock::time_point failedAfter{},failedBefore{};
};
struct DeadLetterPage { std::vector<DeadLetter> items; std::size_t offset=0,totalMatches=0; bool hasMore=false; };
struct DeadLetterAuditEntry {
 EventId id{};
 std::string action,detail;
 std::chrono::system_clock::time_point at{};
 bool success=false;
};
struct DeadLetterStoreMetrics {
 JournalStorageMetrics journal,auditJournal;
 std::size_t activeRecords=0,retainedPayloadBytes=0,auditRecords=0;
 std::int64_t oldestRecordAgeMs=0;
};
class EventDeadLetterStore final {
public:
 explicit EventDeadLetterStore(std::filesystem::path,DeadLetterStoreOptions={});
 bool Put(DeadLetter);
 bool Erase(EventId);
 bool Retry(EventId,const std::function<bool(const DeadLetter&)>&);
 std::vector<DeadLetter> Snapshot()const;
 DeadLetterPage List(const DeadLetterFilter&,std::size_t offset,std::size_t limit)const;
 std::vector<DeadLetterAuditEntry> AuditSnapshot(std::size_t offset=0,std::size_t limit=100)const;
 std::vector<DeadLetterAuditEntry> RedriveHistory(EventId)const;
 std::size_t Size()const noexcept;
 bool ApplyRetention(const std::filesystem::path&,std::chrono::hours,std::size_t,std::chrono::system_clock::time_point,std::string&);
 bool ApplyConfiguredRetention(const std::filesystem::path&,std::chrono::system_clock::time_point,std::string&);
 bool Compact(const std::filesystem::path&,std::string&);
 bool RestoreBackup(const std::filesystem::path&,std::string&);
 JournalStorageMetrics StorageMetrics()const noexcept;
 DeadLetterStoreMetrics Metrics()const noexcept;
 const DeadLetterStoreOptions& Options()const noexcept{return options_;}
private:
 bool Load();
 bool AppendAuditLocked(const DeadLetterAuditEntry&);
 void IndexLocked(const DeadLetter&);
 void UnindexLocked(const DeadLetter&);
 mutable std::mutex mutex_;
 EventJournal journal_,auditJournal_;
 DeadLetterStoreOptions options_;
 std::map<std::uint64_t,DeadLetter> letters_;
 std::map<std::string,std::set<std::uint64_t>> typeIndex_;
 std::size_t retainedPayloadBytes_=0;
 std::vector<DeadLetterAuditEntry> audit_;
};
}