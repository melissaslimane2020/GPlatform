#include "Engine/Recovery/CrashRecoveryStore.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#include <vector>
using namespace Engine;
namespace {
std::filesystem::path path(const char* n){return std::filesystem::temp_directory_path()/(std::string("gplatform_")+n+".wal");}
std::vector<std::byte> bytes(const char* s){auto p=reinterpret_cast<const std::byte*>(s);return {p,p+std::char_traits<char>::length(s)};}
void clean(const std::filesystem::path& p){std::error_code e;std::filesystem::remove(p,e);}
void unit(){auto p=path("unit");clean(p);CrashRecoveryStore s(p);assert(s.recover());auto v=bytes("value");assert(s.put("key",v));auto g=s.get("key");assert(g&&g.value()&&*g.value()==v);assert(s.erase("key"));assert(!s.get("key").value());clean(p);}
void integration(){auto p=path("integration");clean(p);{CrashRecoveryStore s(p);assert(s.recover());assert(s.put("alpha",bytes("one")));assert(s.put("beta",bytes("two")));}{CrashRecoveryStore s(p);auto r=s.recover();assert(r&&r.value().recovered_records==2);assert(s.get("alpha").value());assert(s.get("beta").value());}clean(p);}
void concurrency(){auto p=path("concurrency");clean(p);CrashRecoveryStore s(p);assert(s.recover());std::atomic<int> ok{0};std::vector<std::thread> ts;for(int t=0;t<8;++t)ts.emplace_back([&,t]{for(int i=0;i<100;++i){auto k="k"+std::to_string(t)+"-"+std::to_string(i);if(s.put(k,bytes("v")))++ok;}});for(auto& t:ts)t.join();assert(ok==800);CrashRecoveryStore reopened(p);assert(reopened.recover());assert(reopened.snapshot().size()==800);clean(p);}
void stress(){auto p=path("stress");clean(p);CrashRecoveryStore s(p);assert(s.recover());constexpr int n=1000;auto start=std::chrono::steady_clock::now();for(int i=0;i<n;++i)assert(s.put("key"+std::to_string(i),bytes("payload")));auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();std::cout<<"durable_appends,elapsed_ns,appends_per_second\n"<<n<<','<<ns<<','<<(ns?1e9*n/ns:0)<<'\n';clean(p);}
void recovery(){auto p=path("recovery");clean(p);{CrashRecoveryStore s(p);assert(s.recover());assert(s.put("committed",bytes("yes")));}{std::ofstream f(p,std::ios::binary|std::ios::app);f.write("GCR",3);}CrashRecoveryStore s(p);auto r=s.recover();assert(r&&r.value().repaired_tail&&r.value().discarded_incomplete_bytes==3);assert(s.get("committed").value());assert(s.put("after",bytes("restart")));CrashRecoveryStore again(p);assert(again.recover());assert(again.get("after").value());clean(p);}
void security(){auto p=path("security");clean(p);CrashRecoveryOptions o;o.maximum_key_bytes=8;o.maximum_value_bytes=8;o.maximum_record_bytes=128;CrashRecoveryStore s(p,o);assert(s.recover());assert(!s.put("key-too-long",bytes("v")));assert(!s.put("k",bytes("value-too-long")));clean(p);}
}
int main(int argc,char**argv){assert(argc==2);std::string m=argv[1];if(m=="unit")unit();else if(m=="integration")integration();else if(m=="concurrency")concurrency();else if(m=="stress")stress();else if(m=="recovery")recovery();else if(m=="security")security();else assert(false);}
