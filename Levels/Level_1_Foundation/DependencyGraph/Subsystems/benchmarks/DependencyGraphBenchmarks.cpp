#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <atomic>
#include <chrono>
#include <iostream>
#include <string>
#include <thread>
#include <vector>
using namespace GPlatform::DependencyGraph;
using Clock=std::chrono::steady_clock;
static long long Micros(Clock::time_point start){return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-start).count();}
int main(){
 std::cout<<"nodes,edges,commit_us,adjacency_10000_us,ancestors_us,parallel_40000_us,approximate_snapshot_bytes\n";
 for(const std::size_t count:{1000u,10000u,50000u}){
  SnapshotStore store;auto tx=store.BeginTransaction();for(std::size_t i=0;i<count;++i){Node n;n.id="node-"+std::to_string(i);n.kind="benchmark";n.source={"graph-benchmark",n.id,"1"};if(!tx.AddNode(std::move(n)))return 2;}
  std::size_t edgeCount=0;for(std::size_t i=1;i<count;++i)for(std::size_t offset=1;offset<=2&&offset<=i;++offset){Edge e;e.id="edge-"+std::to_string(i)+"-"+std::to_string(i-offset);e.from="node-"+std::to_string(i);e.to="node-"+std::to_string(i-offset);e.type=EdgeType::Requires;e.source={"graph-benchmark",e.id,"1"};if(!tx.AddEdge(std::move(e)))return 3;++edgeCount;}
  auto started=Clock::now();auto snapshot=tx.Commit();const auto commitUs=Micros(started);if(!snapshot)return 4;
  std::atomic<std::size_t> checksum{0};started=Clock::now();for(std::size_t i=0;i<10000;++i)checksum.fetch_add(snapshot.Value()->Outgoing("node-"+std::to_string(i%count)).size(),std::memory_order_relaxed);const auto adjacencyUs=Micros(started);
  started=Clock::now();auto ancestors=GraphAnalyzer::Ancestors(*snapshot.Value(),"node-"+std::to_string(count-1));const auto ancestorsUs=Micros(started);if(!ancestors)return 5;
  started=Clock::now();std::vector<std::thread> workers;for(int worker=0;worker<4;++worker)workers.emplace_back([&,worker]{for(std::size_t i=0;i<10000;++i)checksum.fetch_add(snapshot.Value()->Incoming("node-"+std::to_string((i+worker)%count)).size(),std::memory_order_relaxed);});for(auto& worker:workers)worker.join();const auto parallelUs=Micros(started);
  const auto estimated= count*sizeof(Node)+edgeCount*sizeof(Edge)+count*32+edgeCount*48;
  std::cout<<count<<","<<edgeCount<<","<<commitUs<<","<<adjacencyUs<<","<<ancestorsUs<<","<<parallelUs<<","<<estimated<<"\n";
 }
 return 0;
}