#pragma once
#include "EventJournal.hpp"
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
namespace GPlatform::Events {
// A checkpoint cursor belongs to exactly one consumer and one ordered event stream.
// Empty scope fields are meaningful values, not wildcards.
struct CheckpointKey final {
 std::string consumerId,eventType,tenantId,workspaceId,projectId,channel,partitionKey;
 bool Valid()const noexcept;
};
// A strong lifetime handle. It keeps the journal, lock, and recovered cursor map alive
// independently of the EventCheckpointStore facade that created it.
class EventCheckpointStore;
class EventCheckpointHandle final {
public:
 EventCheckpointHandle()=default;
 bool Commit(std::string,std::uint64_t)const;
 std::optional<std::uint64_t>Get(const std::string&)const;
 bool Commit(const CheckpointKey&,std::uint64_t)const;
 std::optional<std::uint64_t>Get(const CheckpointKey&)const;
 bool Compact(const std::filesystem::path& backupPath,std::string& error);
 bool RestoreBackup(const std::filesystem::path& backupPath,std::string& error);
 JournalStorageMetrics StorageMetrics()const noexcept;
 explicit operator bool()const noexcept{return static_cast<bool>(state_);}
private:
 struct State;
 explicit EventCheckpointHandle(std::shared_ptr<State> state):state_(std::move(state)){}
 std::shared_ptr<State>state_;
 friend class EventCheckpointStore;
};
class EventCheckpointStore final{
public:
 explicit EventCheckpointStore(std::filesystem::path);
 EventCheckpointStore(const EventCheckpointStore&)=delete;
 EventCheckpointStore&operator=(const EventCheckpointStore&)=delete;
 EventCheckpointStore(EventCheckpointStore&&)noexcept=default;
 EventCheckpointStore&operator=(EventCheckpointStore&&)noexcept=default;
 // Copies of this handle keep storage alive after the facade is destroyed.
 EventCheckpointHandle GetHandle()const noexcept{return EventCheckpointHandle(state_);}
 // Legacy unscoped API retained for existing callers and journal recovery.
 bool Commit(std::string,std::uint64_t);
 std::optional<std::uint64_t>Get(const std::string&)const;
 bool Commit(const CheckpointKey&,std::uint64_t);
 std::optional<std::uint64_t>Get(const CheckpointKey&)const;
private:
 std::shared_ptr<EventCheckpointHandle::State>state_;
};
}
