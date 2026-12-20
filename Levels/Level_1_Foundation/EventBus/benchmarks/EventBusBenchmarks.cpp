#include <GPlatform/Events/Events.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <vector>
using namespace GPlatform::Events;
struct BenchEvent{std::uint64_t sequence=0;std::array<std::byte,256>payload{};};
int main(int argc,char**argv){std::size_t n=argc>1?static_cast<std::size_t>(std::strtoull(argv[1],nullptr,10)):50000;if(!n||n>1000000){std::cerr<<"event count must be in [1,1000000]\n";return 2;}EventBus bus;std::uint64_t received=0;auto sub=bus.Subscribe<BenchEvent>([&](const BenchEvent&){++received;});std::vector<std::uint64_t>latencies;latencies.reserve(n);auto start=std::chrono::steady_clock::now();for(std::size_t i=0;i<n;++i){auto t=std::chrono::steady_clock::now();auto r=bus.Publish(BenchEvent{i,{}});if(r.status!=EventStatus::Delivered)return 3;latencies.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-t).count());}auto seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();std::sort(latencies.begin(),latencies.end());auto pct=[&](double p){return latencies[std::min(latencies.size()-1,static_cast<std::size_t>(p*(latencies.size()-1)))];};std::cout<<"count="<<n<<" events_per_second="<<static_cast<std::uint64_t>(n/seconds)<<" p50_ns="<<pct(.50)<<" p95_ns="<<pct(.95)<<" received="<<received<<"\n";bus.Shutdown();return received==n?0:4;}