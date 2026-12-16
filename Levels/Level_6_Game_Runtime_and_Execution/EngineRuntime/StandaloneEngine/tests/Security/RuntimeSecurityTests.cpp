#include "Engine/Plugins/PluginManager.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>
#include <vector>
using namespace Engine;
static PluginSecurityPolicy plugin_policy(const std::filesystem::path&p){PluginSecurityPolicy x;x.trusted_roots.insert(std::filesystem::canonical(p).parent_path());auto h=sha256_file(p);assert(h);x.trusted_sha256.insert(h.value());x.granted_capabilities.insert("logging");return x;}
static RuntimeSecurityContext context(RuntimeSecurityAuthority&a){assert(a.register_principal("editor"));assert(a.grant("editor",SecurityCapability::PluginLoad));assert(a.grant("editor",SecurityCapability::PluginUnload));auto c=a.issue_context("editor");assert(c);return c.value();}
static void unit(){RuntimeSecurityAuthority a;assert(!a.register_principal(""));assert(a.register_principal("editor"));auto c=a.issue_context("editor");assert(c);assert(!a.authorize(c.value(),SecurityCapability::PluginLoad));assert(a.grant("editor",SecurityCapability::PluginLoad));assert(a.authorize(c.value(),SecurityCapability::PluginLoad));assert(a.revoke("editor",SecurityCapability::PluginLoad));assert(!a.authorize(c.value(),SecurityCapability::PluginLoad));auto s=a.statistics();assert(s.allowed==1&&s.denied==2&&s.principal_count==1);}
static void integration(const std::filesystem::path&p){RuntimeSecurityAuthority a;auto c=context(a);PluginManager m(plugin_policy(p),&a);assert(!m.load(p));assert(m.load(p,c));assert(m.size()==1);assert(m.unload("dynamic-test",c));assert(m.size()==0);}
static void concurrency(){RuntimeSecurityAuthority a;auto c=context(a);std::atomic<int> ok{0};std::vector<std::thread> ts;for(int i=0;i<8;++i)ts.emplace_back([&]{for(int n=0;n<10000;++n)if(a.authorize(c,SecurityCapability::PluginLoad))++ok;});for(auto&t:ts)t.join();assert(ok==80000);auto s=a.statistics();assert(s.allowed==80000&&s.denied==0);}
static void stress(){RuntimeSecurityAuthority a;auto c=context(a);auto begin=std::chrono::steady_clock::now();for(int i=0;i<200000;++i)assert(a.authorize(c,SecurityCapability::PluginLoad));auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-begin).count();std::cout<<"authorizations,elapsed_ns,authorizations_per_second\n"<<200000<<','<<ns<<','<<(ns?200000.0e9/ns:0)<<'\n';}
static void recovery(){RuntimeSecurityAuthority a;auto c=context(a);assert(a.authorize(c,SecurityCapability::PluginLoad));assert(a.revoke("editor",SecurityCapability::PluginLoad));assert(!a.authorize(c,SecurityCapability::PluginLoad));assert(a.grant("editor",SecurityCapability::PluginLoad));assert(a.authorize(c,SecurityCapability::PluginLoad));}
static void security(){RuntimeSecurityAuthority a,b;auto c=context(a);assert(!b.authorize(c,SecurityCapability::PluginLoad));RuntimeSecurityContext forged;assert(!a.authorize(forged,SecurityCapability::PluginLoad));assert(a.revoke_principal("editor"));assert(!a.authorize(c,SecurityCapability::PluginLoad));assert(!a.grant("missing",SecurityCapability::PluginLoad));}
int main(int argc,char**argv){assert(argc==3);auto p=std::filesystem::canonical(argv[1]);std::string m=argv[2];if(m=="unit")unit();else if(m=="integration")integration(p);else if(m=="concurrency")concurrency();else if(m=="stress")stress();else if(m=="recovery")recovery();else if(m=="security")security();else assert(false);std::cout<<"runtime security "<<m<<" passed\n";}
