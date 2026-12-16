#include "Engine/Concurrency/LockFreeMpmcQueue.hpp"
#include <atomic>
#include <cassert>
#include <cstdint>
#include <thread>
#include <vector>
int main() {
 constexpr int P=4,C=4,N=12000,T=P*N; Engine::LockFreeMpmcQueue<std::uint32_t> q(1024);
 std::vector<std::atomic<unsigned char>> seen(T); for(auto& x:seen)x.store(0);
 std::atomic<int> consumed{0},bad{0}; std::vector<std::thread> threads;
 for(int p=0;p<P;++p)threads.emplace_back([&,p]{for(int i=0;i<N;++i){auto v=static_cast<std::uint32_t>(p*N+i);while(!q.try_enqueue(v))std::this_thread::yield();}});
 for(int c=0;c<C;++c)threads.emplace_back([&]{std::uint32_t v{};while(consumed.load(std::memory_order_acquire)<T){if(q.try_dequeue(v)){if(v>=T||seen[v].fetch_add(1)!=0)bad.fetch_add(1);consumed.fetch_add(1,std::memory_order_release);}else std::this_thread::yield();}});
 for(auto& t:threads)t.join(); assert(consumed==T&&bad==0); for(auto& x:seen)assert(x.load()==1);
}