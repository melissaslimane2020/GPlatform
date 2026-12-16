#pragma once
#include "EventJournal.hpp"
#include <utility>
namespace GPlatform::Events {
class EventPersistenceStore final {
public:
 explicit EventPersistenceStore(std::filesystem::path path):journal_(std::move(path)){}
 bool Store(std::string type,std::span<const std::byte> payload,std::uint64_t* sequence=nullptr){return journal_.Append(std::move(type),payload,sequence);}
 bool Read(const std::function<bool(const JournalRecord&)>& visitor,std::string& error)const{return journal_.Replay(visitor,error);}
 std::uint64_t LastSequence()const noexcept{return journal_.LastSequence();}
private: EventJournal journal_;
};
} // namespace GPlatform::Events
