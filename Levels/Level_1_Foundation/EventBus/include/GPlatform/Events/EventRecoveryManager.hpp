#pragma once
#include "EventPersistenceStore.hpp"
#include <functional>
namespace GPlatform::Events {
struct EventRecoveryReport { std::uint64_t replayed=0; bool success=false; std::string error; };
class EventRecoveryManager final {
public:
 using Replayer=std::function<bool(const JournalRecord&)>;
 EventRecoveryReport Recover(const EventPersistenceStore& store,const Replayer& replayer)const;
};
} // namespace GPlatform::Events
