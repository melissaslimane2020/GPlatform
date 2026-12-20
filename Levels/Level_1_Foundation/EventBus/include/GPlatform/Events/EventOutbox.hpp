#pragma once
#include "EventId.hpp"
#include "EventJournal.hpp"
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>
namespace GPlatform::Events {
struct OutboxEvent{EventId id{};std::string type,source,producerId,tenantId,workspaceId,channel,partitionKey,idempotencyKey,traceIdHex,spanId,parentSpanId,destinationPeer,destinationTopic;std::uint32_t schemaVersion=1;std::uint64_t correlationId=0,causationId=0,sequence=0;std::int64_t createdAtUnixMs=0,publishedAtUnixMs=0,lastAttemptAtUnixMs=0,ackDeadlineUnixMs=0,nextAttemptAtUnixMs=0;std::uint32_t retryAttempts=0;std::string lastError;std::uint8_t traceFlags=0,priority=0,classification=1;std::vector<std::byte>payload;std::string projectId;std::int64_t expiresAtUnixMs=0;};
struct OutboxMaintenanceMetrics{std::uint64_t journalBytes=0,acknowledgementsSinceCompaction=0,compactions=0,retainedEventIdentities=0;};
class EventOutbox final{public:
 static constexpr std::uint64_t CompactionAckThreshold=128;
 static constexpr std::uint64_t CompactionMinJournalBytes=4ull*1024*1024;
 static constexpr std::int64_t IdempotencyRetentionMs=7ll*24*60*60*1000;
 static constexpr std::size_t MaxRetainedEventIdentities=1'000'000;
 explicit EventOutbox(std::filesystem::path);bool Append(OutboxEvent,bool* inserted=nullptr);bool Acknowledge(EventId);std::size_t Expire(std::int64_t nowUnixMs);bool CompactRetention(std::string&error);bool RetentionCompactionHealthy()const noexcept;OutboxMaintenanceMetrics MaintenanceMetrics()const noexcept;bool RecordAttempt(EventId,std::int64_t nowUnixMs,std::int64_t ackDeadlineUnixMs,std::int64_t nextAttemptUnixMs);bool ScheduleRetry(EventId,std::int64_t nextAttemptUnixMs,std::string lastError);bool ResetRetry(EventId,std::int64_t nowUnixMs,std::string reason);std::vector<OutboxEvent>Pending()const;bool Replay(const std::function<bool(const OutboxEvent&)>&)const;std::size_t Size()const;
private:bool Load();bool CompactLocked(std::int64_t nowUnixMs);bool MaybeCompactLocked(std::int64_t nowUnixMs);mutable std::mutex mutex_;EventJournal journal_;bool retentionCompactionHealthy_=true;std::uint64_t acknowledgementsSinceCompaction_=0,compactionCount_=0;std::int64_t oldestRetainedTombstoneAtUnixMs_=0;std::map<std::uint64_t,OutboxEvent>pending_;std::map<std::uint64_t,std::int64_t>seen_;};
}