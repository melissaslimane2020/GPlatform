#pragma once
#include "../EventJournal.hpp"
#include "../EventId.hpp"
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
namespace GPlatform::Events::Distributed {
enum class PeerEventDecision { New, Duplicate, Stale, Conflict };
class PeerStateStore final {
public:
 explicit PeerStateStore(std::filesystem::path);
 PeerStateStore(const PeerStateStore&)=delete;PeerStateStore&operator=(const PeerStateStore&)=delete;
 PeerEventDecision Inspect(const std::string&,const std::string&,const std::string&,EventId,std::uint64_t)const;
 bool CommitProcessed(const std::string&,const std::string&,const std::string&,EventId,std::uint64_t);
 std::uint64_t LastSequence(const std::string&,const std::string&,const std::string&)const;
private:
 struct Scope{std::string peer,partition,consumer;bool operator<(const Scope&o)const noexcept{return peer<o.peer||(peer==o.peer&&(partition<o.partition||(partition==o.partition&&consumer<o.consumer)));}};
 struct Entry{std::uint64_t sequence=0;};bool Load();mutable std::mutex mutex_;EventJournal journal_;std::map<Scope,std::uint64_t>last_;std::map<Scope,std::map<std::uint64_t,Entry>>processed_;
};
} // namespace GPlatform::Events::Distributed
