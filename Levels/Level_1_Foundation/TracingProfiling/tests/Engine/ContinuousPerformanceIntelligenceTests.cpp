#include "Engine/Diagnostics/ContinuousPerformanceIntelligence.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <iostream>
#include <thread>
#include <vector>
using namespace Engine;
namespace {
ContinuousPerformanceIntelligence make(){PerformancePolicy p;p.minimum_current_samples=3;p.current_window_capacity=9;p.history_capacity=1000;p.regression_threshold=0.10;return ContinuousPerformanceIntelligence(p);}
void unit(){auto d=make();assert(d.establish_baseline("frame_ms","linux-x64",{10,10,11,9,10},PerformanceDirection::HigherIsWorse));for(double x:{10.,10.,10.}){auto a=d.observe({"frame_ms","linux-x64",x,1});assert(a&&a.value().status==PerformanceStatus::Healthy);}assert(!d.establish_baseline("bad","env",{1,2},PerformanceDirection::HigherIsWorse));}
void integration(){auto d=make();assert(d.establish_baseline("frame_ms","build-A",{10,10,10,10,10},PerformanceDirection::HigherIsWorse));PerformanceAssessment a;for(double x:{13.,13.,13.}){auto r=d.observe({"frame_ms","build-A",x,7});assert(r);a=r.value();}assert(a.status==PerformanceStatus::Regression);assert(d.export_csv().find("regression")!=std::string::npos);}
void concurrency(){auto d=make();assert(d.establish_baseline("ops","env",{100,100,100},PerformanceDirection::LowerIsWorse));std::atomic<int> ok{0};std::vector<std::thread> ts;for(int t=0;t<8;++t)ts.emplace_back([&,t]{for(int i=0;i<1000;++i)if(d.observe({"ops","env",100.0+(t%2),static_cast<std::uint64_t>(i)}))++ok;});for(auto& t:ts)t.join();assert(ok==8000);}
void stress(){auto d=make();assert(d.establish_baseline("latency","host",{1,1,1,1,1},PerformanceDirection::HigherIsWorse));constexpr int n=50000;auto start=std::chrono::steady_clock::now();for(int i=0;i<n;++i)assert(d.observe({"latency","host",1.0+(i%7)*0.001,static_cast<std::uint64_t>(i)}));auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();std::cout<<"observations,elapsed_ns,observations_per_second\n"<<n<<','<<ns<<','<<(ns?1e9*n/ns:0)<<'\n';}
void recovery(){auto d=make();assert(d.establish_baseline("cpu","host",{20,20,20},PerformanceDirection::HigherIsWorse));assert(!d.observe({"cpu","host",NAN,1}));assert(d.observe({"cpu","host",20,1}));assert(d.observe({"cpu","host",20,2}));assert(d.observe({"cpu","host",20,3}));}
void security(){auto d=make();assert(!d.observe({std::string(129,'x'),"host",1,1}));assert(!d.establish_baseline("m","e",{1,NAN,2},PerformanceDirection::HigherIsWorse));assert(!d.establish_baseline("m","e",{1,2,3},PerformanceDirection::HigherIsWorse));assert(d.establish_baseline("m","e",{1,2,3},PerformanceDirection::HigherIsWorse));}
}
int main(int argc,char**argv){assert(argc==2);std::string m=argv[1];if(m=="unit")unit();else if(m=="integration")integration();else if(m=="concurrency")concurrency();else if(m=="stress")stress();else if(m=="recovery")recovery();else if(m=="security")security();else assert(false);}
