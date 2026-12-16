#include "Engine/Plugins/PluginManager.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>
namespace {
Engine::PluginSecurityPolicy policy_for(const std::filesystem::path&p){Engine::PluginSecurityPolicy x;x.trusted_roots.insert(std::filesystem::canonical(p).parent_path());auto h=Engine::sha256_file(p);assert(h);x.trusted_sha256.insert(h.value());x.granted_capabilities.insert("logging");x.allow_in_process_execution=true;return x;}
void unit(const std::filesystem::path&p){auto dir=std::filesystem::temp_directory_path()/"gplatform_sha256_vector.txt";{std::ofstream f(dir,std::ios::binary);f<<"abc";}auto h=Engine::sha256_file(dir);assert(h&&h.value()=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");std::filesystem::remove(dir);Engine::PluginManager deny;assert(!deny.load(p));auto pol=policy_for(p);auto r=Engine::validate_plugin_file(p,pol);assert(r&&r.value().binary_bytes>0&&r.value().sha256.size()==64);}
void integration(const std::filesystem::path&p){Engine::PluginManager m(policy_for(p));assert(m.load(p));assert(m.size()==1&&m.find("dynamic-test"));assert(m.unload("dynamic-test"));assert(!m.find("dynamic-test")&&m.size()==0);}
void concurrency(const std::filesystem::path&p){std::atomic<int>ok{0};std::vector<std::thread>ts;for(int i=0;i<8;++i)ts.emplace_back([&]{for(int n=0;n<20;++n){Engine::PluginManager m(policy_for(p));if(m.load(p)&&m.find("dynamic-test")&&m.unload("dynamic-test"))++ok;}});for(auto&t:ts)t.join();assert(ok==160);}
void stress(const std::filesystem::path&p){const auto begin=std::chrono::steady_clock::now();for(int i=0;i<250;++i){Engine::PluginManager m(policy_for(p));assert(m.load(p));assert(m.unload("dynamic-test"));}auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-begin).count();std::cout<<"loads,elapsed_ns,loads_per_second\n"<<250<<','<<ns<<','<<(ns?250.0e9/ns:0)<<'\n';}
void recovery(const std::filesystem::path&p){auto bad=policy_for(p);bad.trusted_sha256.clear();bad.trusted_sha256.insert(std::string(64,'0'));{Engine::PluginManager m(bad);assert(!m.load(p)&&m.size()==0);}Engine::PluginManager recovered(policy_for(p));assert(recovered.load(p));assert(recovered.unload("dynamic-test"));}
void security(const std::filesystem::path&p){auto closed=policy_for(p);closed.allow_in_process_execution=false;Engine::PluginManager default_deny(closed);assert(!default_deny.load(p)&&default_deny.size()==0);auto pol=policy_for(p);pol.granted_capabilities.clear();Engine::PluginManager no_cap(pol);assert(!no_cap.load(p)&&no_cap.size()==0);pol=policy_for(p);pol.maximum_binary_bytes=1;assert(!Engine::validate_plugin_file(p,pol));pol=policy_for(p);pol.trusted_roots.clear();pol.trusted_roots.insert(p.parent_path() / "untrusted-root-that-does-not-exist");assert(!Engine::validate_plugin_file(p,pol));}
}
int main(int argc,char**argv){assert(argc==3);std::filesystem::path p=std::filesystem::canonical(argv[1]);std::string mode=argv[2];if(mode=="unit")unit(p);else if(mode=="integration")integration(p);else if(mode=="concurrency")concurrency(p);else if(mode=="stress")stress(p);else if(mode=="recovery")recovery(p);else if(mode=="security")security(p);else assert(false);}
