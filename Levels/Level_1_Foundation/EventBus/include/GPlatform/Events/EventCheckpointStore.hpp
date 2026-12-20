#pragma once
#include "EventJournal.hpp"
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>
namespace GPlatform::Events {class EventCheckpointStore final{public:explicit EventCheckpointStore(std::filesystem::path);bool Commit(std::string,std::uint64_t);std::optional<std::uint64_t>Get(const std::string&)const;private:bool Load();mutable std::mutex mutex_;EventJournal journal_;std::map<std::string,std::uint64_t>checkpoints_;};}