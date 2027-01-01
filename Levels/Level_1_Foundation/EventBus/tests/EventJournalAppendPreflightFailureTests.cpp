#include <GPlatform/Events/EventJournal.hpp>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
using namespace GPlatform::Events;
namespace {
struct TemporaryDirectory {
 std::filesystem::path path;
 TemporaryDirectory() {
  const auto stamp=std::chrono::steady_clock::now().time_since_epoch().count();
  path=std::filesystem::temp_directory_path()/("gplatform-event-journal-preflight-"+std::to_string(stamp));
  std::filesystem::create_directories(path);
 }
 ~TemporaryDirectory(){std::error_code ignored;std::filesystem::remove_all(path,ignored);}
};
std::vector<std::byte> Bytes(std::string_view value){
 std::vector<std::byte> result;result.reserve(value.size());
 for(const unsigned char ch:value)result.push_back(static_cast<std::byte>(ch));
 return result;
}
}
int main(){
 TemporaryDirectory temporary;
 const auto journalPath=temporary.path/"preflight.journal";
 const auto payload=Bytes("must-not-be-published");
 {
  EventJournal journal(journalPath);
  std::uint64_t sequence=77;
  assert(journal.AppendDetailed("",payload,&sequence)==JournalAppendStatus::NotCommitted);
  assert(journal.LastAppendStatus()==JournalAppendStatus::NotCommitted);
  assert(journal.LastSequence()==0&&sequence==77);
  // EventJournal materializes a valid empty backing file at construction.
  // A rejected preflight append must leave that file present but byte-empty.
  assert(std::filesystem::exists(journalPath));
  assert(std::filesystem::file_size(journalPath)==0);
 }
 {
  EventJournal journal(journalPath,[](JournalFaultPoint point)->bool{
   if(point==JournalFaultPoint::BeforeWrite)throw std::runtime_error("injected pre-write failure");
   return false;
  });
  std::uint64_t sequence=91;
  assert(journal.AppendDetailed("Rejected",payload,&sequence)==JournalAppendStatus::NotCommitted);
  assert(journal.LastAppendStatus()==JournalAppendStatus::NotCommitted);
  assert(journal.LastSequence()==0&&sequence==91);
  // A pre-write fault must not append bytes to the initialized empty journal.
  assert(std::filesystem::exists(journalPath));
  assert(std::filesystem::file_size(journalPath)==0);
  std::string error;std::size_t visited=0;
  assert(journal.Replay([&](const JournalRecord&){++visited;return true;},error));
  assert(error.empty()&&visited==0);
 }
 {
  EventJournal reopened(journalPath);
  assert(reopened.LastSequence()==0);
  std::uint64_t sequence=0;
  assert(reopened.Append("Accepted",payload,&sequence));
  assert(sequence==1&&reopened.LastSequence()==1);
  std::string error;std::size_t visited=0;
  assert(reopened.Replay([&](const JournalRecord& record){
   ++visited;assert(record.sequence==1);assert(record.type=="Accepted");
   assert(record.payload==payload);return true;
  },error));
  assert(error.empty()&&visited==1);
 }
 return 0;
}
