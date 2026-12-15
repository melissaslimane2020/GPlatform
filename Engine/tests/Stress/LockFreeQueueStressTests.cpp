#include "Engine/Concurrency/LockFreeMpmcQueue.hpp"
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <thread>
int main(int argc,char** argv) {
 const std::uint64_t n=argc>1?std::strtoull(argv[1],nullptr,10):1000000;
 Engine::LockFreeMpmcQueue<std::uint64_t> q(4096);
 const auto start=std::chrono::steady_clock::now();
 std::thread p([&]{for(std::uint64_t i=0;i<n;++i)while(!q.try_enqueue(i))std::this_thread::yield();});
 std::uint64_t expected=0,v=0;
 while(expected<n){if(q.try_dequeue(v)){assert(v==expected);++expected;}else std::this_thread::yield();}
 p.join(); assert(!q.try_dequeue(v));
 const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();
 const double seconds=static_cast<double>(ns)/1.0e9;
 std::cout<<"items,elapsed_ns,items_per_second\n"<<n<<','<<ns<<','<<(seconds>0?static_cast<double>(n)/seconds:0.0)<<'\n';
}