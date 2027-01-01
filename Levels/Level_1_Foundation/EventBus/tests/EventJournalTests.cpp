#include <GPlatform/Events/EventRecoveryManager.hpp>
#include <GPlatform/Events/EventJournal.hpp>
#include <fstream>
#include <cassert>
#include <filesystem>
#include <string>
#include <stdexcept>
using namespace GPlatform::Events;
#ifdef _WIN32
#include <process.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif
static int RunLockProbe(const char* executable,const std::filesystem::path& journalPath,bool expectLocked) {
#ifdef _WIN32
 const auto result=_spawnl(_P_WAIT,executable,executable,"--journal-lock-probe",expectLocked?"locked":"free",journalPath.string().c_str(),static_cast<char*>(nullptr));
 return result<0?-1:static_cast<int>(result);
#else
 const pid_t child=::fork();
 if(child<0)return -1;
 if(child==0) {
  ::execl(executable,executable,"--journal-lock-probe",expectLocked?"locked":"free",journalPath.c_str(),static_cast<char*>(nullptr));
  _exit(127);
 }
 int status=0;
 if(::waitpid(child,&status,0)<0)return -1;
 return WIFEXITED(status)?WEXITSTATUS(status):-1;
#endif
}
int main(int argc,char** argv){
 if(argc==4&&std::string(argv[1])=="--journal-lock-probe") {
  const bool expectLocked=std::string(argv[2])=="locked";
  try { EventJournal probe(argv[3]); return expectLocked?1:0; }
  catch(const std::exception&) { return expectLocked?0:1; }
 }
 const auto path=std::filesystem::temp_directory_path()/"gplatform-event-journal-test.bin";
 std::error_code ec;std::filesystem::remove(path,ec);
 {EventPersistenceStore store(path);const std::string text="payload";std::vector<std::byte> bytes;for(unsigned char c:text)bytes.push_back(static_cast<std::byte>(c));std::uint64_t seq=0;assert(store.Store("TestEvent",bytes,&seq)&&seq==1);assert(store.LastSequence()==1);}
 {EventPersistenceStore store(path);assert(store.LastSequence()==1);EventRecoveryManager recovery;std::string recovered;auto report=recovery.Recover(store,[&](const JournalRecord&r){assert(r.sequence==1);assert(r.type=="TestEvent");for(auto b:r.payload)recovered.push_back(static_cast<char>(std::to_integer<unsigned char>(b)));return true;});assert(report.success&&report.replayed==1&&recovered=="payload");}
 std::filesystem::remove(path,ec);

 // A flush failure after a complete write is explicitly uncertain. The
 // process must not reuse the sequence or append more records until reopen.
 const auto uncertainPath=std::filesystem::temp_directory_path()/"gplatform-event-journal-uncertain.bin";
 std::filesystem::remove(uncertainPath,ec);
 {
  EventJournal journal(uncertainPath,[](JournalFaultPoint p){return p==JournalFaultPoint::AfterWriteBeforeFlush;});
  const std::string payload="uncertain";std::vector<std::byte> bytes;for(unsigned char ch:payload)bytes.push_back(static_cast<std::byte>(ch));
  assert(journal.AppendDetailed("Uncertain",bytes)==JournalAppendStatus::DurabilityUncertain);
  assert(journal.LastSequence()==1);
  assert(journal.AppendDetailed("MustNotAppend",bytes)==JournalAppendStatus::DurabilityUncertain);
 }
 {EventJournal recovered(uncertainPath);assert(recovered.LastSequence()==1);}
 std::filesystem::remove(uncertainPath,ec);
 // Failure before writing must not consume a sequence.
 const auto beforePath=std::filesystem::temp_directory_path()/"gplatform-event-journal-before.bin";
 std::filesystem::remove(beforePath,ec);
 {EventJournal journal(beforePath,[](JournalFaultPoint p){return p==JournalFaultPoint::BeforeWrite;});
  assert(journal.AppendDetailed("NotWritten",{})==JournalAppendStatus::NotCommitted);
  assert(journal.LastSequence()==0);}
 std::filesystem::remove(beforePath,ec);

 // The caller's sequence output is published only after a durable commit.
 // A rejected pre-write attempt must leave both the output and journal
 // sequence untouched, while a subsequent successful append uses sequence 1.
 const auto sequenceContractPath=std::filesystem::temp_directory_path()/"gplatform-event-journal-sequence-contract.bin";
 std::filesystem::remove(sequenceContractPath,ec);
 {
  bool rejectBeforeWrite=true;
  EventJournal journal(sequenceContractPath,[&](JournalFaultPoint point){
   return rejectBeforeWrite&&point==JournalFaultPoint::BeforeWrite;
  });
  std::uint64_t publishedSequence=77;
  assert(journal.AppendDetailed("Rejected",{},&publishedSequence)==JournalAppendStatus::NotCommitted);
  assert(journal.LastAppendStatus()==JournalAppendStatus::NotCommitted);
  assert(journal.LastSequence()==0);
  assert(publishedSequence==77);
  rejectBeforeWrite=false;
  assert(journal.AppendDetailed("Committed",{},&publishedSequence)==JournalAppendStatus::Committed);
  assert(journal.LastAppendStatus()==JournalAppendStatus::Committed);
  assert(journal.LastSequence()==1);
  assert(publishedSequence==1);
 }
 {
  EventJournal recovered(sequenceContractPath);
  assert(recovered.LastSequence()==1);
  std::string error;
  std::size_t replayed=0;
  assert(recovered.Replay([&](const JournalRecord& record){
   assert(record.sequence==1);
   assert(record.type=="Committed");
   ++replayed;
   return true;
  },error));
  assert(replayed==1);
 }
 std::filesystem::remove(sequenceContractPath,ec);

 // Only an incomplete tail is repairable, and repair always preserves a backup.
 const auto tailPath=std::filesystem::temp_directory_path()/"gplatform-event-journal-tail.bin";
 std::filesystem::remove(tailPath,ec);
 {EventJournal journal(tailPath);assert(journal.Append("Stable",{}));}
 {std::ofstream tail(tailPath,std::ios::binary|std::ios::app);tail.write("BAD",3);}
 {EventJournal repaired(tailPath);auto report=repaired.LastRecoveryReport();assert(report.repaired&&report.lastValidSequence==1&&std::filesystem::exists(report.backupPath));assert(repaired.LastSequence()==1);assert(repaired.Append("AfterRepair",{}));std::filesystem::remove(report.backupPath,ec);}
 std::filesystem::remove(tailPath,ec);

 // Streaming replay of a large journal retains at most one bounded record buffer.
 const auto largePath=std::filesystem::temp_directory_path()/"gplatform-event-journal-large.bin";
 std::filesystem::remove(largePath,ec);
 {
  EventJournal journal(largePath);std::vector<std::byte> chunk(1024*1024,std::byte{0x5a});
  for(int i=0;i<32;++i)assert(journal.Append("LargeRecord",chunk));
 }
 {
  EventJournal journal(largePath);std::size_t count=0;std::string error;
  assert(journal.Replay([&](const JournalRecord& record){assert(record.payload.size()==1024*1024);++count;return true;},error));
  assert(count==32);assert(journal.LastReplayPeakBufferedBytes()<=EventJournal::MaxRecordPayloadBytes+std::string("LargeRecord").size());
  assert(journal.LastReplayPeakBufferedBytes()==1024*1024+std::string("LargeRecord").size());
 }
 std::filesystem::remove(largePath,ec);
 // A declared oversized record is corruption, not a repairable torn tail.
 const auto oversizedPath=std::filesystem::temp_directory_path()/"gplatform-event-journal-oversized.bin";
 std::filesystem::remove(oversizedPath,ec);
 {std::ofstream out(oversizedPath,std::ios::binary);auto put=[&](std::uint64_t value,unsigned bytes){for(unsigned i=0;i<bytes;++i)out.put(static_cast<char>((value>>(i*8))&0xff));};put(0x4A455047,4);put(1,2);put(1,2);put(static_cast<std::uint64_t>(EventJournal::MaxRecordPayloadBytes)+1,4);put(1,8);put(0,4);out.put('X');}
 bool oversizedRejected=false;try{EventJournal rejected(oversizedPath);}catch(const std::runtime_error&){oversizedRejected=true;}assert(oversizedRejected);std::filesystem::remove(oversizedPath,ec);
 // A sparse file beyond the global journal limit is rejected before any record allocation.
 const auto hugePath=std::filesystem::temp_directory_path()/"gplatform-event-journal-too-large.bin";
 std::filesystem::remove(hugePath,ec);
 {std::ofstream out(hugePath,std::ios::binary);out.put('\0');}
 std::filesystem::resize_file(hugePath,EventJournal::MaxFileBytes+1,ec);assert(!ec);
 bool hugeRejected=false;try{EventJournal rejected(hugePath);}catch(const std::runtime_error&){hugeRejected=true;}assert(hugeRejected);std::filesystem::remove(hugePath,ec);
 // Corruption inside a complete record is rejected and never auto-repaired.
 const auto corruptPath=std::filesystem::temp_directory_path()/"gplatform-event-journal-corrupt.bin";
 std::filesystem::remove(corruptPath,ec);
 {EventJournal journal(corruptPath);assert(journal.Append("CorruptMe",{}));}
 {std::fstream file(corruptPath,std::ios::binary|std::ios::in|std::ios::out);file.seekp(24);file.put('X');}
 bool corruptRejected=false;try{EventJournal rejected(corruptPath);}catch(const std::runtime_error&){corruptRejected=true;}assert(corruptRejected);std::filesystem::remove(corruptPath,ec);
 
 // The OS lock is process-wide, acquired before recovery, and retained for
 // the complete EventJournal lifetime. A second process must fail fast.
 const auto processLockPath=std::filesystem::temp_directory_path()/"gplatform-event-journal-process-lock.bin";
 std::filesystem::remove(processLockPath,ec);
 std::filesystem::remove(processLockPath.string()+".lock",ec);
 {
  EventJournal owner(processLockPath);
  assert(RunLockProbe(argv[0],processLockPath,true)==0);
  assert(owner.Append("OwnerRecord",{}));
 }
 assert(RunLockProbe(argv[0],processLockPath,false)==0);
 { EventJournal reopened(processLockPath);assert(reopened.LastSequence()==1); }
 std::filesystem::remove(processLockPath,ec);
 std::filesystem::remove(processLockPath.string()+".lock",ec);

}
