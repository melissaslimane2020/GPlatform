#include "Engine/Concurrency/LockFreeMpmcQueue.hpp"
#include <cassert>
struct Item { static inline int alive=0; int value{}; explicit Item(int v=0) noexcept:value(v){++alive;} Item(Item&& x) noexcept:value(x.value){++alive;x.value=-1;} Item& operator=(Item&& x) noexcept{value=x.value;x.value=-1;return *this;} ~Item() noexcept{--alive;} };
int main(){ {Engine::LockFreeMpmcQueue<Item> q(8); for(int i=0;i<6;++i)assert(q.try_enqueue(Item{i})); Item out; for(int i=0;i<3;++i)assert(q.try_dequeue(out)); assert(Item::alive==4);} assert(Item::alive==0); }