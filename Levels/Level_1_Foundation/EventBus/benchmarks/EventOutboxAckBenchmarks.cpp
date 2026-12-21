#include <GPlatform/Events/EventOutbox.hpp>
#include "BenchmarkProcessMetrics.hpp"
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>
using namespace GPlatform::Events;
int main(int argc,char**argv){
 const std::size_t count=argc>1?static_cast<std::size_t>(std::stoull(argv[1])):20000;
 if(count==0||count>250000){std::cerr<<"event count must be in [1,250000]\n";return 2;}
 const auto path=std::filesystem::temp_directory_path()/"gplatform-outbox-ack-benchmark.journal";std::error_code ec;std::filesystem::remove(path,ec);
 std::vector<std::uint64_t>latencies,appendLatencies;latencies.reserve(count);appendLatencies.reserve(count);std::size_t acknowledged=0;
 const auto processBefore=Benchmarks::CaptureProcessMetrics();
 const auto started=std::chrono::steady_clock::now();
 {
  EventOutbox outbox(path);
  for(std::size_t i=0;i<count;++i){OutboxEvent event;event.id={static_cast<std::uint64_t>(i+1)};event.type="benchmark.durable";event.source="outbox-ack-benchmark";event.schemaVersion=1;event.payload.resize(512,std::byte{0x5a});
   const auto appendBegin=std::chrono::steady_clock::now();if(!outbox.Append(std::move(event)))return 3;
   appendLatencies.push_back(static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-appendBegin).count()));
   const auto begin=std::chrono::steady_clock::now();if(!outbox.Acknowledge(EventId{static_cast<std::uint64_t>(i+1)}))return 4;
   latencies.push_back(static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-begin).count()));++acknowledged;
  }
  std::string error;if(!outbox.CompactRetention(error)){std::cerr<<error<<"\n";return 5;}
  const auto metrics=outbox.MaintenanceMetrics();std::sort(latencies.begin(),latencies.end());std::sort(appendLatencies.begin(),appendLatencies.end());const auto pct=[&](const std::vector<std::uint64_t>&samples,double p){return samples[std::min(samples.size()-1,static_cast<std::size_t>(p*(samples.size()-1)))];};
  const auto seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count();
  std::cout<<"durable_events="<<acknowledged<<" events_per_second="<<static_cast<std::uint64_t>(acknowledged/seconds)<<" append_p50_ns="<<pct(appendLatencies,.50)<<" append_p95_ns="<<pct(appendLatencies,.95)<<" append_p99_ns="<<pct(appendLatencies,.99)<<" ack_p50_ns="<<pct(latencies,.50)<<" ack_p95_ns="<<pct(latencies,.95)<<" ack_p99_ns="<<pct(latencies,.99)<<" ack_max_ns="<<latencies.back()<<" compactions="<<metrics.compactions<<" final_journal_bytes="<<metrics.journalBytes<<"\n";
  const auto processAfter=Benchmarks::CaptureProcessMetrics();
  Benchmarks::PrintProcessMetricDelta(processBefore,processAfter,seconds);
  std::cout<<'\\n';
  const auto processAfter=Benchmarks::CaptureProcessMetrics();
  Benchmarks::PrintProcessMetricDelta(processBefore,processAfter,seconds);
  std::cout<<"\\n";
 }
 std::filesystem::remove(path,ec);return acknowledged==count?0:6;
}
