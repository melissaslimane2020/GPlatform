#include "Engine/Memory/Allocator.hpp"
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <string_view>
int main(int argc,char** argv){
 const std::size_t iterations=argc>1?static_cast<std::size_t>(std::strtoull(argv[1],nullptr,10)):1000000;
 Engine::HeapAllocator heap;Engine::BudgetAllocator budget(heap,64u*1024u*1024u);
 const auto start=std::chrono::steady_clock::now();
 std::size_t completed=0;
 for(std::size_t i=0;i<iterations;++i){const std::size_t bytes=16+(i%240);void* p=budget.allocate(bytes,alignof(std::max_align_t));if(!p)break;static_cast<std::byte*>(p)[0]=std::byte{0x5a};budget.deallocate(p);++completed;}
 const auto elapsed=std::chrono::steady_clock::now()-start;
 const double seconds=std::chrono::duration<double>(elapsed).count();
 std::cout<<"allocator,iterations,seconds,operations_per_second,peak_bytes\n"
          <<"budgeted_heap,"<<completed<<","<<seconds<<","<<(seconds>0?completed/seconds:0)<<","<<budget.peak_bytes()<<"\n";
 return completed==iterations?0:1;
}
