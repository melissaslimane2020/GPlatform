#include <GPlatform/Events/EventRecoveryManager.hpp>
#include <cassert>
#include <filesystem>
#include <string>
using namespace GPlatform::Events;
int main(){
 const auto path=std::filesystem::temp_directory_path()/"gplatform-event-journal-test.bin";
 std::error_code ec;std::filesystem::remove(path,ec);
 {EventPersistenceStore store(path);const std::string text="payload";std::vector<std::byte> bytes;for(unsigned char c:text)bytes.push_back(static_cast<std::byte>(c));std::uint64_t seq=0;assert(store.Store("TestEvent",bytes,&seq)&&seq==1);assert(store.LastSequence()==1);}
 {EventPersistenceStore store(path);assert(store.LastSequence()==1);EventRecoveryManager recovery;std::string recovered;auto report=recovery.Recover(store,[&](const JournalRecord&r){assert(r.sequence==1);assert(r.type=="TestEvent");for(auto b:r.payload)recovered.push_back(static_cast<char>(std::to_integer<unsigned char>(b)));return true;});assert(report.success&&report.replayed==1&&recovered=="payload");}
 std::filesystem::remove(path,ec);
}
