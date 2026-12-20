#include <GPlatform/Events/EventDeadLetterStore.hpp>
#include <cassert>
#include <chrono>
#include <filesystem>
using namespace GPlatform::Events;
int main(){
 const auto p=std::filesystem::temp_directory_path()/"gplatform-deadletters.bin";std::error_code ec;std::filesystem::remove(p,ec);const auto id=NextEventId();const auto now=std::chrono::system_clock::now();
 {EventDeadLetterStore s(p);assert(s.Put(DeadLetter{id,"CombatEvent","listener crashed",4,now-std::chrono::hours(24*40)}));assert(s.Size()==1);}
 {EventDeadLetterStore s(p);auto v=s.Snapshot();assert(v.size()==1&&v[0].id==id&&v[0].attempts==4&&v[0].reason=="listener crashed");assert(s.Erase(id));assert(s.Size()==0);}
 {EventDeadLetterStore s(p);assert(s.Size()==0);const auto old=NextEventId(),fresh=NextEventId();assert(s.Put(DeadLetter{old,"OldEvent","expired",1,now-std::chrono::hours(24*45)}));assert(s.Put(DeadLetter{fresh,"FreshEvent","keep",1,now}));const auto backup=p.string()+".retention-backup";std::filesystem::remove(backup,ec);std::string error;assert(s.ApplyRetention(backup,std::chrono::hours(24*30),100,now,error));assert(s.Size()==1&&s.Snapshot().front().id==fresh);assert(s.Metrics().activeRecords==1&&s.Metrics().oldestRecordAgeMs>=0&&s.Metrics().journal.fileBytes>0);assert(std::filesystem::exists(backup));assert(s.RestoreBackup(backup,error));assert(s.Size()==2);const auto newest=NextEventId();assert(s.Put(DeadLetter{newest,"NewestEvent","keep newest",1,now+std::chrono::hours(1)}));const auto countBackup=p.string()+".count-backup";std::filesystem::remove(countBackup,ec);assert(s.ApplyRetention(countBackup,std::chrono::hours(24*365),1,now,error));assert(s.Size()==1&&s.Snapshot().front().id==newest);assert(s.RestoreBackup(countBackup,error));assert(s.Size()==3);assert(s.Compact(p.string()+".compact-backup",error));{EventDeadLetterStore compacted(p);assert(compacted.Size()==3);}assert(s.StorageMetrics().fileBytes==std::filesystem::file_size(p));std::filesystem::remove(backup,ec);std::filesystem::remove(countBackup,ec);std::filesystem::remove(p.string()+".compact-backup",ec);}
 std::filesystem::remove(p,ec);
}
