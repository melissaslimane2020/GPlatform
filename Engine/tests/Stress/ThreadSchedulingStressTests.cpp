#include "Engine/Threading/ThreadPool.hpp"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>
#include <vector>
int main(int argc,char** argv){
 const int n=argc>1?std::atoi(argv[1]):250000;Engine::ThreadPool pool(std::max(2u,std::thread::hardware_concurrency()));std::atomic<int> done{0};std::vector<std::future<void>> fs;fs.reserve(n);
 auto start=std::chrono::steady_clock::now();for(int i=0;i<n;++i){auto pr=(i%16==0)?Engine::TaskPriority::High:((i%4==0)?Engine::TaskPriority::Background:Engine::TaskPriority::Normal);fs.push_back(pool.submit(pr,[&]{done.fetch_add(1,std::memory_order_relaxed);}));}
 for(auto& f:fs)f.get();auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();auto s=pool.stats();assert(done==n&&s.completed==static_cast<std::uint64_t>(n));std::cout<<"tasks,elapsed_ns,tasks_per_second,stolen,steal_attempts,failed_steals\n"<<n<<','<<ns<<','<<(ns?static_cast<double>(n)*1e9/ns:0)<<','<<s.stolen<<','<<s.steal_attempts<<','<<s.failed_steals<<'\n';
}