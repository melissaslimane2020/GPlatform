#include "Engine/Platform/PlatformCapabilities.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <iostream>
#include <string>
#include <thread>
#include <vector>
using namespace Engine;
static void unit(){auto c=PlatformCapabilitiesDetector::detect();assert(c.pointer_bits==32||c.pointer_bits==64);assert(c.logical_processors>=1);assert(c.operating_system!="Unknown");assert(c.cpu_vendor.back()==char{0});}
static void integration(){auto a=PlatformCapabilitiesDetector::detect(),b=PlatformCapabilitiesDetector::detect();assert(a.operating_system==b.operating_system&&a.architecture==b.architecture);assert(a.pointer_bits==b.pointer_bits);assert(!a.runtime_avx2||a.runtime_avx);assert(!a.runtime_avx||a.runtime_sse2||a.architecture!=CpuArchitecture::X86_64);}
static void concurrency(){std::atomic<bool> ok{true};std::vector<std::thread> ts;for(int i=0;i<8;++i)ts.emplace_back([&]{for(int n=0;n<2000;++n){auto c=PlatformCapabilitiesDetector::detect();if((c.pointer_bits!=32&&c.pointer_bits!=64)||c.logical_processors==0)ok=false;}});for(auto& t:ts)t.join();assert(ok);}
static void stress(){auto start=std::chrono::steady_clock::now();std::uint64_t digest=0;for(int i=0;i<100000;++i){auto c=PlatformCapabilitiesDetector::detect();digest^=(static_cast<std::uint64_t>(c.logical_processors)<<((i%8)*8))^c.physical_memory_bytes^c.pointer_bits;}auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();std::cout<<"queries=100000 elapsed_ns="<<ns<<" digest="<<digest<<std::endl;}
static void recovery(){auto a=PlatformCapabilitiesDetector::detect(),b=PlatformCapabilitiesDetector::detect();assert(a.operating_system==b.operating_system&&a.pointer_bits==b.pointer_bits);}
static void security(){auto c=PlatformCapabilitiesDetector::detect();assert(c.logical_processors>=1);assert(c.pointer_bits<=128);assert(c.cpu_vendor.back()==char{0});}
int main(int argc,char**argv){assert(argc==2);std::string m=argv[1];if(m=="unit")unit();else if(m=="integration")integration();else if(m=="concurrency")concurrency();else if(m=="stress")stress();else if(m=="recovery")recovery();else if(m=="security")security();else assert(false);std::cout<<"platform capability "<<m<<" passed"<<std::endl;}
