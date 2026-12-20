#include "GPlatform/Events/EventDeadLetterStore.hpp"
#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <utility>
namespace GPlatform::Events {namespace {
void W(std::vector<std::byte>&o,std::uint64_t v,unsigned n){for(unsigned i=0;i<n;++i)o.push_back(static_cast<std::byte>((v>>(8*i))&255));}
bool R(std::span<const std::byte>b,std::size_t&p,std::uint64_t&v,unsigned n){if(p+n>b.size())return false;v=0;for(unsigned i=0;i<n;++i)v|=static_cast<std::uint64_t>(std::to_integer<unsigned char>(b[p++]))<<(8*i);return true;}
std::vector<std::byte>E(const DeadLetter&d){std::vector<std::byte>o;auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(d.failedAt.time_since_epoch()).count();W(o,d.id.value,8);W(o,d.attempts,4);W(o,static_cast<std::uint64_t>(ms),8);W(o,d.type.size(),4);W(o,d.reason.size(),4);for(unsigned char c:d.type)o.push_back(static_cast<std::byte>(c));for(unsigned char c:d.reason)o.push_back(static_cast<std::byte>(c));W(o,d.payload.size(),4);o.insert(o.end(),d.payload.begin(),d.payload.end());return o;}
bool D(std::span<const std::byte>b,DeadLetter&d){std::size_t p=0;std::uint64_t id,a,ms,tl,rl;if(!R(b,p,id,8)||!R(b,p,a,4)||!R(b,p,ms,8)||!R(b,p,tl,4)||!R(b,p,rl,4)||tl>1024*1024||rl>4*1024*1024||tl>b.size()-p||rl>b.size()-p-tl)return false;d.id={id};d.attempts=static_cast<std::uint32_t>(a);d.failedAt=std::chrono::system_clock::time_point(std::chrono::milliseconds(static_cast<std::int64_t>(ms)));for(std::uint64_t i=0;i<tl;++i)d.type.push_back(static_cast<char>(std::to_integer<unsigned char>(b[p++])));for(std::uint64_t i=0;i<rl;++i)d.reason.push_back(static_cast<char>(std::to_integer<unsigned char>(b[p++])));if(p<b.size()){std::uint64_t n;if(!R(b,p,n,4)||n>64u*1024u*1024u||n!=b.size()-p)return false;d.payload.assign(b.begin()+static_cast<std::ptrdiff_t>(p),b.end());}return static_cast<bool>(d.id)&&!d.type.empty();}
bool Same(const DeadLetter&a,const DeadLetter&b){return a.id==b.id&&a.type==b.type&&a.reason==b.reason&&a.attempts==b.attempts&&a.failedAt==b.failedAt&&a.payload==b.payload;}
}
EventDeadLetterStore::EventDeadLetterStore(std::filesystem::path p):journal_(std::move(p)){if(!Load())throw std::runtime_error("Failed to load dead-letter store");}
bool EventDeadLetterStore::Load(){letters_.clear();bool ok=true;std::string error;bool read=journal_.Replay([&](const JournalRecord&r){if(r.type=="DeadLetterPut"){DeadLetter d;if(!D(r.payload,d)){ok=false;return false;}std::erase_if(letters_,[&](const auto&x){return x.id==d.id;});letters_.push_back(std::move(d));return true;}if(r.type=="DeadLetterErase"){std::size_t p=0;std::uint64_t id;if(!R(r.payload,p,id,8)||p!=r.payload.size()){ok=false;return false;}std::erase_if(letters_,[&](const auto&x){return x.id.value==id;});return true;}ok=false;return false;},error);return read&&ok;}
bool EventDeadLetterStore::Put(DeadLetter d){if(!d.id||d.type.empty()||d.type.size()>1024*1024||d.reason.size()>4*1024*1024||d.payload.size()>64u*1024u*1024u)return false;std::scoped_lock l(mutex_);auto b=E(d);if(!journal_.Append("DeadLetterPut",b))return false;auto i=std::find_if(letters_.begin(),letters_.end(),[&](const auto&x){return x.id==d.id;});if(i==letters_.end())letters_.push_back(std::move(d));else *i=std::move(d);return true;}
bool EventDeadLetterStore::Erase(EventId id){if(!id)return false;std::scoped_lock l(mutex_);auto i=std::find_if(letters_.begin(),letters_.end(),[&](const auto&x){return x.id==id;});if(i==letters_.end())return false;std::vector<std::byte>b;W(b,id.value,8);if(!journal_.Append("DeadLetterErase",b))return false;letters_.erase(i);return true;}
bool EventDeadLetterStore::Retry(EventId id,const std::function<bool(const DeadLetter&)>&fn){if(!id||!fn)return false;DeadLetter copy;{std::scoped_lock l(mutex_);auto i=std::find_if(letters_.begin(),letters_.end(),[&](const auto&x){return x.id==id;});if(i==letters_.end())return false;copy=*i;}bool ok=false;try{ok=fn(copy);}catch(...){return false;}if(!ok)return false;std::scoped_lock l(mutex_);auto i=std::find_if(letters_.begin(),letters_.end(),[&](const auto&x){return x.id==id;});if(i==letters_.end()||!Same(*i,copy))return false;std::vector<std::byte>b;W(b,id.value,8);if(!journal_.Append("DeadLetterErase",b))return false;letters_.erase(i);return true;}
bool EventDeadLetterStore::Compact(const std::filesystem::path&backupPath,std::string&error){
 std::scoped_lock l(mutex_);if(!journal_.BackupTo(backupPath,error))return false;std::vector<JournalRecord>snapshot;snapshot.reserve(letters_.size());
 for(const auto&letter:letters_){auto payload=E(letter);if(payload.empty())return false;snapshot.push_back({0,"DeadLetterPut",std::move(payload)});}
 return journal_.Rewrite(snapshot,error);
}
bool EventDeadLetterStore::RestoreBackup(const std::filesystem::path&backupPath,std::string&error){
 std::scoped_lock l(mutex_);if(!journal_.RestoreFrom(backupPath,error))return false;return Load();
}
bool EventDeadLetterStore::ApplyRetention(const std::filesystem::path&backupPath,std::chrono::hours maxAge,std::size_t maxEntries,std::chrono::system_clock::time_point now,std::string&error){
 error.clear();if(maxAge<=std::chrono::hours::zero()||maxEntries==0){error="Dead-letter retention requires a positive age and entry limit";return false;}
 std::scoped_lock l(mutex_);if(!journal_.BackupTo(backupPath,error))return false;const auto cutoff=now-maxAge;
 std::vector<EventId>remove;for(const auto&letter:letters_)if(letter.failedAt<cutoff)remove.push_back(letter.id);
 std::vector<const DeadLetter*>ordered;ordered.reserve(letters_.size());for(const auto&letter:letters_)ordered.push_back(&letter);
 std::sort(ordered.begin(),ordered.end(),[](const DeadLetter*a,const DeadLetter*b){return a->failedAt==b->failedAt?a->id.value<b->id.value:a->failedAt<b->failedAt;});
 const auto excess=ordered.size()>maxEntries?ordered.size()-maxEntries:0;
 for(std::size_t i=0;i<excess;++i)if(std::find(remove.begin(),remove.end(),ordered[i]->id)==remove.end())remove.push_back(ordered[i]->id);
 for(const auto id:remove){std::vector<std::byte>b;W(b,id.value,8);if(!journal_.Append("DeadLetterErase",b)){error="Failed to persist dead-letter retention deletion";return false;}std::erase_if(letters_,[&](const DeadLetter&letter){return letter.id==id;});}
 std::vector<JournalRecord>snapshot;snapshot.reserve(letters_.size());for(const auto&letter:letters_)snapshot.push_back({0,"DeadLetterPut",E(letter)});
 return journal_.Rewrite(snapshot,error);
}
JournalStorageMetrics EventDeadLetterStore::StorageMetrics()const noexcept{return journal_.StorageMetrics();}
DeadLetterStoreMetrics EventDeadLetterStore::Metrics()const noexcept{
 std::scoped_lock l(mutex_);DeadLetterStoreMetrics metrics;metrics.journal=journal_.StorageMetrics();metrics.activeRecords=letters_.size();
 if(!letters_.empty()){const auto oldest=std::min_element(letters_.begin(),letters_.end(),[](const DeadLetter&a,const DeadLetter&b){return a.failedAt<b.failedAt;})->failedAt;const auto age=std::chrono::system_clock::now()-oldest;metrics.oldestRecordAgeMs=std::max<std::int64_t>(0,std::chrono::duration_cast<std::chrono::milliseconds>(age).count());}
 return metrics;
}
std::vector<DeadLetter>EventDeadLetterStore::Snapshot()const{std::scoped_lock l(mutex_);return letters_;}std::size_t EventDeadLetterStore::Size()const noexcept{std::scoped_lock l(mutex_);return letters_.size();}
}