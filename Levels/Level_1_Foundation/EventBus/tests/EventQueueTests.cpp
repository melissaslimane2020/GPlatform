#include <GPlatform/Events/EventQueue.hpp>
#include <cassert>
#include <chrono>
#include <future>
#include <vector>
#include <thread>
#include <atomic>
using namespace GPlatform::Events;
int main(){
 {
  EventQueue q({1,QueueOverflow::RejectNewest});int ran=0;
  assert(q.Push([&]{++ran;}));assert(!q.Push([&]{ran+=100;}));assert(q.Size()==1);
  auto m=q.Metrics();assert(m.depth==1&&m.capacity==1&&m.highWatermark==1);
  assert(m.accepted==1&&m.rejected==1&&m.dropped==0);
  std::function<void()>f;assert(q.WaitPop(f));f();assert(ran==1);
  q.Close();assert(!q.WaitPop(f));assert(q.Metrics().closed);
 }
 {
  EventQueue q({2,QueueOverflow::DropOldest});int ran=0;
  assert(q.Push([&]{ran=1;}));assert(q.Push([&]{ran=2;}));assert(q.Push([&]{ran=3;}));
  auto m=q.Metrics();assert(m.accepted==3&&m.dropped==1&&m.depth==2);
  std::function<void()>f;assert(q.WaitPop(f));f();assert(ran==2);
  assert(q.WaitPop(f));f();assert(ran==3);
 }
 {
  EventQueue q({1,QueueOverflow::BlockProducer});assert(q.Push([]{}));
  auto p=std::async(std::launch::async,[&]{return q.Push([]{});});
  for(int i=0;i<100&&q.Metrics().blockedProducers==0;++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));
  assert(q.Metrics().blockedProducers==1);
  std::function<void()>f;assert(q.WaitPop(f));f();
  assert(p.wait_for(std::chrono::seconds(1))==std::future_status::ready);assert(p.get());assert(q.Size()==1);
 }
 {
  EventQueue q({1,QueueOverflow::BlockProducer});assert(q.Push([]{}));
  auto p=std::async(std::launch::async,[&]{return q.Push([]{});});
  for(int i=0;i<100&&q.Metrics().blockedProducers==0;++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));
  q.Close(false);assert(p.wait_for(std::chrono::seconds(1))==std::future_status::ready);assert(!p.get());
  auto m=q.Metrics();assert(m.depth==0&&m.dropped==1&&m.rejected==1);
 }
 {
  EventQueue q({2,QueueOverflow::DropOldest});std::vector<int>ran;
  assert(q.Push([&]{ran.push_back(1);},EventPriority::High));
  assert(q.Push([&]{ran.push_back(2);},EventPriority::Background));
  std::size_t dropped=0;assert(q.PushFor([&]{ran.push_back(3);},std::chrono::milliseconds(0),EventPriority::Normal,&dropped)==QueuePushStatus::Accepted);assert(dropped==1);
  std::function<void()>task;assert(q.WaitPop(task));task();assert(q.WaitPop(task));task();assert((ran==std::vector<int>{1,3}));
 }
 {
  EventQueue q({128,QueueOverflow::RejectNewest});
  int selected=-1;
  assert(q.Push([&]{selected=99;},EventPriority::Background));
  std::atomic<bool>producing{true};std::thread producer([&]{while(producing.load(std::memory_order_acquire)){(void)q.Push([]{},EventPriority::Critical);std::this_thread::sleep_for(std::chrono::milliseconds(2));}});
  for(int i=0;i<500&&q.Size()<80;++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));assert(q.Size()>=80);std::this_thread::sleep_for(std::chrono::milliseconds(1100));
  std::function<void()>task;assert(q.WaitPop(task));task();assert(selected==99);producing.store(false,std::memory_order_release);producer.join();
 }

}
