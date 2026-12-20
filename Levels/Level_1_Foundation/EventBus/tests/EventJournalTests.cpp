#include <GPlatform/Events/EventRecoveryManager.hpp>
#include <GPlatform/Events/EventJournal.hpp>
#include <fstream>
#include <cassert>
#include <filesystem>
#include <string>
#include <stdexcept>
using namespace GPlatform::Events;
int main(){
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
 // Only an incomplete tail is repairable, and repair always preserves a backup.
 const auto tailPath=std::filesystem::temp_directory_path()/"gplatform-event-journal-tail.bin";
 std::filesystem::remove(tailPath,ec);
 {EventJournal journal(tailPath);assert(journal.Append("Stable",{}));}
 {std::ofstream tail(tailPath,std::ios::binary|std::ios::app);tail.write("BAD",3);}
 {EventJournal repaired(tailPath);auto report=repaired.LastRecoveryReport();assert(report.repaired&&report.lastValidSequence==1&&std::filesystem::exists(report.backupPath));assert(repaired.LastSequence()==1);assert(repaired.Append("AfterRepair",{}));std::filesystem::remove(report.backupPath,ec);}
 std::filesystem::remove(tailPath,ec);

}
