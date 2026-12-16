#include "Engine/Engine.hpp"
#include <cassert>
#include <cstdint>
int main() {
 Engine::LockFreeMpmcQueue<std::uint64_t> queue(16);
 for(std::uint64_t i=0;i<16;++i) assert(queue.try_enqueue(i));
 for(std::uint64_t i=0,value=0;i<16;++i) { assert(queue.try_dequeue(value)); assert(value==i); }
 std::uint64_t empty{}; assert(!queue.try_dequeue(empty));
}