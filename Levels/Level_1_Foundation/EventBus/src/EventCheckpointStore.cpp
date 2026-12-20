#include "GPlatform/Events/EventCheckpointStore.hpp"
#include <stdexcept>
#include <span>
namespace GPlatform::Events {namespace {
void Put(std::vector<std::byte>&o,std::uint64_t v,unsigned n){for(unsigned i=0;i<n;++i)o.push_back(static_cast<std::byte>((v>>(8*i))&255));}
bool Get(std::span<const std::byte>b,std::size_t&p,std::uint64_t&v,unsigned n){if(p+n>b.size())return false;v=0;for(unsigned i=0;i<n;++i)v|=static_cast<std::uint64_t>(std::to_integer<unsigned char>(b[p++]))<<(8*i);return true;}
}
EventCheckpointStore::EventCheckpointStore(std::filesystem::path p):journal_(std::move(p)){if(!Load())throw std::runtime_error("Failed to recover event checkpoints");}
bool EventCheckpointStore::Load(){bool valid=true;std::string error;bool read=journal_.Replay([&](const JournalRecord&r){if(r.type!="ConsumerCheckpoint"){valid=false;return false;}std::size_t p=0;std::uint64_t n,seq;if(!Get(r.payload,p,n,4)||n==0||n>4096||n>r.payload.size()-p)return valid=false;std::string group;for(std::uint64_t i=0;i<n;++i)group.push_back(static_cast<char>(std::to_integer<unsigned char>(r.payload[p++])));if(!Get(r.payload,p,seq,8)||p!=r.payload.size())return valid=false;auto i=checkpoints_.find(group);if(i!=checkpoints_.end()&&seq<i->second)return valid=false;checkpoints_[std::move(group)]=seq;return true;},error);return read&&valid;}
bool EventCheckpointStore::Commit(std::string group,std::uint64_t seq){if(group.empty()||group.size()>4096)return false;std::scoped_lock l(mutex_);auto i=checkpoints_.find(group);if(i!=checkpoints_.end()&&seq<i->second)return false;std::vector<std::byte>b;Put(b,group.size(),4);for(unsigned char c:group)b.push_back(static_cast<std::byte>(c));Put(b,seq,8);const auto status=journal_.AppendDetailed("ConsumerCheckpoint",b);if(status==JournalAppendStatus::NotCommitted)return false;checkpoints_[std::move(group)]=seq;return status==JournalAppendStatus::Committed;}
std::optional<std::uint64_t>EventCheckpointStore::Get(const std::string&g)const{std::scoped_lock l(mutex_);auto i=checkpoints_.find(g);return i==checkpoints_.end()?std::nullopt:std::optional<std::uint64_t>(i->second);}
}