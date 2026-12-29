#include "GPlatform/Events/EventCheckpointStore.hpp"
#include <array>
#include <cstddef>
#include <stdexcept>
#include <span>
#include <vector>
namespace GPlatform::Events {namespace {
void Put(std::vector<std::byte>&o,std::uint64_t v,unsigned n){for(unsigned i=0;i<n;++i)o.push_back(static_cast<std::byte>((v>>(8*i))&255));}
bool Get(std::span<const std::byte>b,std::size_t&p,std::uint64_t&v,unsigned n){if(p+n>b.size())return false;v=0;for(unsigned i=0;i<n;++i)v|=static_cast<std::uint64_t>(std::to_integer<unsigned char>(b[p++]))<<(8*i);return true;}
constexpr std::array<std::size_t,7> FieldLimits{256,512,256,256,256,256,512};
std::array<const std::string*,7> Fields(const CheckpointKey&k){return{&k.consumerId,&k.eventType,&k.tenantId,&k.workspaceId,&k.projectId,&k.channel,&k.partitionKey};}
std::string LegacyMapKey(const std::string&group){std::string key("\0GPLE",5);const auto n=static_cast<std::uint32_t>(group.size());for(unsigned i=0;i<4;++i)key.push_back(static_cast<char>((n>>(8*i))&255));key.append(group);return key;}
std::string Encode(const CheckpointKey&k){std::string out("\0GPCP",5);out.push_back('\1');for(const auto*field:Fields(k)){const auto n=static_cast<std::uint32_t>(field->size());for(unsigned i=0;i<4;++i)out.push_back(static_cast<char>((n>>(8*i))&255));out.append(*field);}return out;}
bool ValidEncoding(const std::string&key){
 if(key.size()<6||key.compare(0,5,std::string("\0GPCP",5))!=0||static_cast<unsigned char>(key[5])!=1)return false;
 std::size_t pos=6;std::array<std::string,7>fields;
 for(std::size_t i=0;i<fields.size();++i){if(pos+4>key.size())return false;std::uint32_t n=0;for(unsigned j=0;j<4;++j)n|=static_cast<std::uint32_t>(static_cast<unsigned char>(key[pos++]))<<(8*j);if(n>FieldLimits[i]||pos+n>key.size())return false;fields[i].assign(key.data()+pos,n);if(fields[i].find('\0')!=std::string::npos)return false;pos+=n;}
 return pos==key.size()&&!fields[0].empty()&&!fields[1].empty();
}
bool ReadRecordKey(std::span<const std::byte>payload,std::string&key,std::uint64_t&seq){std::size_t p=0;std::uint64_t n=0;if(!Get(payload,p,n,4)||n==0||n>4096||n>payload.size()-p)return false;key.reserve(static_cast<std::size_t>(n));for(std::uint64_t i=0;i<n;++i)key.push_back(static_cast<char>(std::to_integer<unsigned char>(payload[p++])));return Get(payload,p,seq,8)&&p==payload.size();}
std::vector<std::byte>MakePayload(const std::string&key,std::uint64_t seq){std::vector<std::byte>b;Put(b,key.size(),4);for(unsigned char c:key)b.push_back(static_cast<std::byte>(c));Put(b,seq,8);return b;}
}
struct EventCheckpointHandle::State{
 mutable std::mutex mutex;
 EventJournal journal;
 std::map<std::string,std::uint64_t>checkpoints;
 explicit State(std::filesystem::path p):journal(std::move(p)){}
 bool Load(){
  checkpoints.clear();bool valid=true;std::string error;
  const bool read=journal.Replay([&](const JournalRecord&r){const bool scoped=r.type=="ConsumerCheckpointScoped";if(!scoped&&r.type!="ConsumerCheckpoint"){valid=false;return false;}std::string key;std::uint64_t seq=0;if(!ReadRecordKey(r.payload,key,seq)||(scoped&&!ValidEncoding(key))){valid=false;return false;}const auto mapKey=scoped?key:LegacyMapKey(key);auto i=checkpoints.find(mapKey);if(i!=checkpoints.end()&&seq<i->second){valid=false;return false;}checkpoints[mapKey]=seq;return true;},error);
  return read&&valid;
 }
};
bool CheckpointKey::Valid()const noexcept{const auto fields=Fields(*this);for(std::size_t i=0;i<fields.size();++i){const auto&v=*fields[i];if(v.size()>FieldLimits[i]||v.find('\0')!=std::string::npos)return false;}return !consumerId.empty()&&!eventType.empty();}
EventCheckpointStore::EventCheckpointStore(std::filesystem::path p):state_(std::make_shared<EventCheckpointHandle::State>(std::move(p))){if(!state_->Load())throw std::runtime_error("Failed to recover event checkpoints");}
bool EventCheckpointHandle::Commit(std::string group,std::uint64_t seq)const{
 if(!state_||group.empty()||group.size()>4096||group.find('\0')!=std::string::npos)return false;const auto mapKey=LegacyMapKey(group);std::scoped_lock l(state_->mutex);auto i=state_->checkpoints.find(mapKey);if(i!=state_->checkpoints.end()&&seq<i->second)return false;auto payload=MakePayload(group,seq);if(state_->journal.AppendDetailed("ConsumerCheckpoint",payload)!=JournalAppendStatus::Committed)return false;state_->checkpoints[mapKey]=seq;return true;
}
std::optional<std::uint64_t>EventCheckpointHandle::Get(const std::string&g)const{if(!state_)return std::nullopt;const auto mapKey=LegacyMapKey(g);std::scoped_lock l(state_->mutex);auto i=state_->checkpoints.find(mapKey);return i==state_->checkpoints.end()?std::nullopt:std::optional<std::uint64_t>(i->second);}
bool EventCheckpointHandle::Commit(const CheckpointKey&key,std::uint64_t seq)const{
 if(!state_||!key.Valid())return false;auto encoded=Encode(key);std::scoped_lock l(state_->mutex);auto i=state_->checkpoints.find(encoded);if(i!=state_->checkpoints.end()&&seq<i->second)return false;auto payload=MakePayload(encoded,seq);if(state_->journal.AppendDetailed("ConsumerCheckpointScoped",payload)!=JournalAppendStatus::Committed)return false;state_->checkpoints[std::move(encoded)]=seq;return true;
}
std::optional<std::uint64_t>EventCheckpointHandle::Get(const CheckpointKey&key)const{if(!state_||!key.Valid())return std::nullopt;const auto encoded=Encode(key);std::scoped_lock l(state_->mutex);auto i=state_->checkpoints.find(encoded);return i==state_->checkpoints.end()?std::nullopt:std::optional<std::uint64_t>(i->second);}
bool EventCheckpointStore::Commit(std::string g,std::uint64_t s){return GetHandle().Commit(std::move(g),s);}
std::optional<std::uint64_t>EventCheckpointStore::Get(const std::string&g)const{return GetHandle().Get(g);}
bool EventCheckpointStore::Commit(const CheckpointKey&k,std::uint64_t s){return GetHandle().Commit(k,s);}
std::optional<std::uint64_t>EventCheckpointStore::Get(const CheckpointKey&k)const{return GetHandle().Get(k);}
bool EventCheckpointHandle::Compact(const std::filesystem::path&backupPath,std::string&error){
 if(!state_){error="Checkpoint store is unavailable";return false;}std::scoped_lock lock(state_->mutex);
 if(!state_->journal.BackupTo(backupPath,error))return false;
 std::vector<JournalRecord>snapshot;snapshot.reserve(state_->checkpoints.size());
 for(const auto&[key,seq]:state_->checkpoints){
  const bool scoped=key.compare(0,5,std::string("\0GPCP",5))==0;std::string storedKey=key;
  if(!scoped){if(key.size()<9||key.compare(0,5,std::string("\0GPLE",5))!=0){error="Invalid legacy checkpoint key during compaction";return false;}std::uint32_t length=0;for(unsigned i=0;i<4;++i)length|=static_cast<std::uint32_t>(static_cast<unsigned char>(key[5+i]))<<(8*i);if(length!=key.size()-9){error="Invalid legacy checkpoint key length during compaction";return false;}storedKey=key.substr(9);}
  auto payload=MakePayload(storedKey,seq);snapshot.push_back({0,scoped?"ConsumerCheckpointScoped":"ConsumerCheckpoint",std::move(payload)});
 }
 return state_->journal.Rewrite(snapshot,error);
}
bool EventCheckpointHandle::RestoreBackup(const std::filesystem::path&backupPath,std::string&error){
 if(!state_){error="Checkpoint store is unavailable";return false;}std::scoped_lock lock(state_->mutex);
 if(!state_->journal.RestoreFrom(backupPath,error))return false;
 return state_->Load();
}
JournalStorageMetrics EventCheckpointHandle::StorageMetrics()const noexcept{return state_?state_->journal.StorageMetrics():JournalStorageMetrics{};}
}
