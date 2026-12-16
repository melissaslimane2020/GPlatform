#include <GPlatform/Events/EventDeliveryExecutor.hpp>
#include <filesystem>
#include <atomic>
#include <cassert>
#include <chrono>
#include <thread>
using namespace GPlatform::Events;
using namespace std::chrono_literals;
int main() {
 DeadLetterQueue dead(8); EventFailureHandler failures(dead); EventDeliveryExecutor executor(failures);
 std::atomic<int> calls{0}; std::atomic<int> completed{0};
 EventRetryPolicy policy; policy.maxAttempts=3; policy.initialDelay=2ms; policy.maxDelay=4ms;
 const auto receipt=executor.Submit(NextEventId(),"Transient",[&] {
   const int n=++calls;
   return n<3?EventResult::Failure(EventStatus::ListenerFailed,"temporary"):
               EventResult{EventStatus::Delivered,1,{}};
 },policy,[&](const EventResult&r,std::uint32_t n){assert(r.Accepted());assert(n==3);++completed;});
 assert(receipt.taskId!=0);
 for(int i=0;i<200&&completed.load()==0;++i)std::this_thread::sleep_for(2ms);
 assert(calls==3&&completed==1&&dead.Size()==0);
 const auto path=std::filesystem::temp_directory_path()/"gplatform-executor-deadletters.bin";
 std::error_code ec;std::filesystem::remove(path,ec);
 {EventDeadLetterStore persistent(path);EventFailureHandler persistentFailures(persistent);EventDeliveryExecutor persistentExecutor(persistentFailures);
  std::atomic<int> attempts{0};auto failed=persistentExecutor.Submit(NextEventId(),"Permanent",[&]{++attempts;return EventResult::Failure(EventStatus::ListenerFailed,"permanent");},policy);
  assert(failed.taskId!=0);for(int i=0;i<200&&persistent.Size()==0;++i)std::this_thread::sleep_for(2ms);
  assert(attempts==3&&persistent.Size()==1);persistentExecutor.Shutdown();}
 {EventDeadLetterStore persistent(path);assert(persistent.Size()==1);assert(persistent.Snapshot()[0].attempts==3);}
 std::filesystem::remove(path,ec);executor.Shutdown();
}
