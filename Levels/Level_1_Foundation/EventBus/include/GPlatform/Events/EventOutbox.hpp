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
struct OutboxEvent{EventId id{};std::string type,source,producerId,tenantId,workspaceId,channel,partitionKey,idempotencyKey,traceIdHex,spanId,parentSpanId,destinationPeer,destinationTopic;std::uint32_t schemaVersion=1;std::uint64_t correlationId=0,causationId=0,sequence=0;std::int64_t createdAtUnixMs=0,publishedAtUnixMs=0;std::uint8_t traceFlags=0,priority=0,classification=1;std::vector<std::byte>payload;};
class EventOutbox final{public:explicit EventOutbox(std::filesystem::path);bool Append(OutboxEvent);bool Acknowledge(EventId);std::vector<OutboxEvent>Pending()const;bool Replay(const std::function<bool(const OutboxEvent&)>&)const;std::size_t Size()const noexcept;
private:bool Load();mutable std::mutex mutex_;EventJournal journal_;std::map<std::uint64_t,OutboxEvent>pending_;std::map<std::uint64_t,bool>seen_;};
}