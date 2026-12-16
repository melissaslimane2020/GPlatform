#include "Engine/Concurrency/LockFreeMpmcQueue.hpp"
#include <cassert>
#include <stdexcept>
#include <string>
int main() {
 bool rejected=false; try { Engine::LockFreeMpmcQueue<int> invalid(3); } catch(const std::invalid_argument&) { rejected=true; } assert(rejected);
 Engine::LockFreeMpmcQueue<std::string> q(4); assert(q.capacity()==4);
 std::string out; assert(!q.try_dequeue(out));
 assert(q.try_enqueue("alpha")); assert(q.try_enqueue("beta")); assert(q.try_enqueue("gamma")); assert(q.try_enqueue("delta")); assert(!q.try_enqueue("overflow"));
 assert(q.try_dequeue(out)&&out=="alpha"); assert(q.try_dequeue(out)&&out=="beta"); assert(q.try_dequeue(out)&&out=="gamma"); assert(q.try_dequeue(out)&&out=="delta"); assert(!q.try_dequeue(out));
}