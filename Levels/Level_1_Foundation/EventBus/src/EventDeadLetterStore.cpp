#include "GPlatform/Events/EventDeadLetterStore.hpp"
#include <algorithm>
#include <chrono>
#include <limits>
#include <stdexcept>
#include <utility>
namespace GPlatform::Events {
namespace {
void Write(std::vector<std::byte>& out,std::uint64_t v,unsigned n){for(unsigned i=0;i<n;++i)out.push_back(static_cast<std::byte>((v>>(8*i))&255));}
bool Read(std::span<const std::byte> in,std::size_t& at,std::uint64_t& v,unsigned n){if(at+n>in.size())return false;v=0;for(unsigned i=0;i<n;++i)v|=static_cast<std::uint64_t>(std::to_integer<unsigned char>(in[at++]))<<(8*i);return true;}
std::vector<std::byte> Encode(const DeadLetter& d){std::vector<std::byte> out;const auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(d.failedAt.time_since_epoch()).count();Write(out,d.id.value,8);Write(out,d.attempts,4);Write(out,static_cast<std::uint64_t>(ms),8);Write(out,d.type.size(),4);Write(out,d.reason.size(),4);for(unsigned char c:d.type)out.push_back(static_cast<std::byte>(c));for(unsigned char c:d.reason)out.push_back(static_cast<std::byte>(c));return out;}
bool Decode(std::span<const std::byte> in,DeadLetter& d){std::size_t at=0;std::uint64_t id,attempts,ms,tl,rl;if(!Read(in,at,id,8)||!Read(in,at,attempts,4)||!Read(in,at,ms,8)||!Read(in,at,tl,4)||!Read(in,at,rl,4)||tl+rl!=in.size()-at)return false;d.id={id};d.attempts=static_cast<std::uint32_t>(attempts);d.failedAt=std::chrono::system_clock::time_point(std::chrono::milliseconds(static_cast<std::int64_t>(ms)));d.type.reserve(static_cast<std::size_t>(tl));d.reason.reserve(static_cast<std::size_t>(rl));for(std::uint64_t i=0;i<tl;++i)d.type.push_back(static_cast<char>(std::to_integer<unsigned char>(in[at++])));for(std::uint64_t i=0;i<rl;++i)d.reason.push_back(static_cast<char>(std::to_integer<unsigned char>(in[at++])));return static_cast<bool>(d.id)&&!d.type.empty();}
}
EventDeadLetterStore::EventDeadLetterStore(std::filesystem::path file):journal_(std::move(file)){if(!Load())throw std::runtime_error("Failed to load persistent dead-letter store");}
bool EventDeadLetterStore::Load(){std::string error;bool accepted=true;const bool read=journal_.Replay([&](const JournalRecord&r){if(r.type=="DeadLetterPut"){DeadLetter d;if(!Decode(r.payload,d)){accepted=false;return false;}letters_.erase(std::remove_if(letters_.begin(),letters_.end(),[&](const auto&x){return x.id==d.id;}),letters_.end());letters_.push_back(std::move(d));return true;}if(r.type=="DeadLetterErase"){std::size_t at=0;std::uint64_t id;if(!Read(r.payload,at,id,8)||at!=r.payload.size()){accepted=false;return false;}std::erase_if(letters_,[&](const auto&x){return x.id.value==id;});return true;}accepted=false;return false;},error);return read&&accepted;}
bool EventDeadLetterStore::Put(DeadLetter d){if(!d.id||d.type.empty())return false;std::scoped_lock lock(mutex_);const auto payload=Encode(d);if(!journal_.Append("DeadLetterPut",payload))return false;auto i=std::find_if(letters_.begin(),letters_.end(),[&](const auto&x){return x.id==d.id;});if(i==letters_.end())letters_.push_back(std::move(d));else *i=std::move(d);return true;}
bool EventDeadLetterStore::Erase(EventId id){if(!id)return false;std::scoped_lock lock(mutex_);auto i=std::find_if(letters_.begin(),letters_.end(),[&](const auto&x){return x.id==id;});if(i==letters_.end())return false;std::vector<std::byte> payload;Write(payload,id.value,8);if(!journal_.Append("DeadLetterErase",payload))return false;letters_.erase(i);return true;}
std::vector<DeadLetter> EventDeadLetterStore::Snapshot()const{std::scoped_lock lock(mutex_);return letters_;}
std::size_t EventDeadLetterStore::Size()const noexcept{std::scoped_lock lock(mutex_);return letters_.size();}
} // namespace GPlatform::Events
