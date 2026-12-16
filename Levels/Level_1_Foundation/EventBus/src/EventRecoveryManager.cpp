#include "GPlatform/Events/EventRecoveryManager.hpp"
namespace GPlatform::Events {
EventRecoveryReport EventRecoveryManager::Recover(const EventPersistenceStore& store,const Replayer& replayer)const{
 EventRecoveryReport report;if(!replayer){report.error="Recovery callback is empty";return report;}
 bool accepted=true;
 const bool read=store.Read([&](const JournalRecord& record){if(!replayer(record)){accepted=false;report.error="Recovery callback rejected sequence "+std::to_string(record.sequence);return false;}++report.replayed;return true;},report.error);
 report.success=read&&accepted;return report;
}
} // namespace GPlatform::Events
