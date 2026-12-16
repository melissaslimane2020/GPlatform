#include <GPlatform/Events/EventQueue.hpp>
#include <cassert>
int main(){using namespace GPlatform::Events;EventQueue q(EventQueuePolicy{1,QueueOverflow::RejectNewest});int ran=0;assert(q.Push([&]{++ran;}));assert(!q.Push([&]{ran+=100;}));assert(q.Size()==1);std::function<void()>task;assert(q.WaitPop(task));task();assert(ran==1);q.Close();assert(!q.WaitPop(task));}
