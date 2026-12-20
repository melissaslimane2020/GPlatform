#pragma once
#include "EventJournal.hpp"
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>
namespace GPlatform::Events {
// A checkpoint cursor belongs to exactly one consumer and one ordered event stream.
// Empty scope fields are meaningful values, not wildcards.
struct CheckpointKey final {
 std::string consumerId,eventType,tenantId,workspaceId,projectId,channel,partitionKey;
 bool Valid()const noexcept;
};
class EventCheckpointStore final{
public:
 explicit EventCheckpointStore(std::filesystem::path);
 // Legacy unscoped API retained for existing callers and journal recovery.
 bool Commit(std::string,std::uint64_t);
 std::optional<std::uint64_t>Get(const std::string&)const;
 // New scoped API. Keys are canonically encoded and stored independently from legacy cursors.
 bool Commit(const CheckpointKey&,std::uint64_t);
 std::optional<std::uint64_t>Get(const CheckpointKey&)const;
private:
 bool Load();
 mutable std::mutex mutex_;
 EventJournal journal_;
 std::map<std::string,std::uint64_t>checkpoints_;
};
}
