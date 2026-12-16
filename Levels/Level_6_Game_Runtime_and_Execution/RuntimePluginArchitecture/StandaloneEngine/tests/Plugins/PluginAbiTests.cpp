#include "Engine/Plugins/PluginManager.hpp"
#include "Engine/Plugins/PluginABI.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>
#include <vector>
namespace {
Engine::PluginSecurityPolicy make_policy(const std::filesystem::path& good,const std::filesystem::path& bad){
    Engine::PluginSecurityPolicy p;
    p.trusted_roots.insert(good.parent_path()); p.trusted_roots.insert(bad.parent_path());
    auto gh=Engine::sha256_file(good),bh=Engine::sha256_file(bad); assert(gh&&bh);
    p.trusted_sha256.insert(gh.value()); p.trusted_sha256.insert(bh.value());
    p.granted_capabilities={"logging"}; p.allow_in_process_execution=true; return p;
}
void unit(){
    auto compatible=Engine::kCurrentPluginAbi;
    assert(Engine::is_plugin_abi_compatible(compatible));
    auto major=compatible; ++major.abi_major; assert(!Engine::is_plugin_abi_compatible(major));
    auto minor=compatible; ++minor.abi_minor; assert(!Engine::is_plugin_abi_compatible(minor));
    auto host=compatible; host.minimum_host_minor=Engine::kPluginAbiMinor+1;
    assert(!Engine::is_plugin_abi_compatible(host));
    auto fingerprint=compatible; fingerprint.abi_fingerprint^=1;
    assert(!Engine::is_plugin_abi_compatible(fingerprint));
    auto truncated=compatible; truncated.struct_size=sizeof(std::uint32_t);
    assert(!Engine::is_plugin_abi_compatible(truncated));
}
void integration(const std::filesystem::path& good,const std::filesystem::path& bad){
    Engine::PluginManager m(make_policy(good,bad)); assert(m.load(good));
    auto before=m.acquire("dynamic-test"); assert(before);
    assert(!m.reload(bad)); auto after=m.acquire("dynamic-test");
    assert(after&&before.get()==after.get()); assert(m.unload("dynamic-test"));
}
void concurrency(const std::filesystem::path& good,const std::filesystem::path& bad){
    Engine::PluginManager m(make_policy(good,bad)); assert(m.load(good));
    std::atomic<bool> failed{false}; std::vector<std::thread> workers;
    for(int n=0;n<6;++n) workers.emplace_back([&]{
        for(int i=0;i<400;++i){ auto lease=m.acquire("dynamic-test");
            if(!lease||lease->required_capabilities().empty()) failed.store(true);
        }
    });
    std::thread reloader([&]{for(int i=0;i<200;++i) if(m.reload(bad)) failed.store(true);});
    for(auto& w:workers) w.join(); reloader.join(); assert(!failed.load());
}
void stress(const std::filesystem::path& good,const std::filesystem::path& bad){
    Engine::PluginManager m(make_policy(good,bad)); assert(m.load(good));
    constexpr int count=1000; auto start=std::chrono::steady_clock::now();
    for(int i=0;i<count;++i) assert(!m.reload(bad));
    auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();
    std::cout<<"rejected_reloads,elapsed_ns,operations_per_second\n"<<count<<','<<ns<<','<<(ns?1.0e9*count/ns:0)<<'\n';
}
void recovery(const std::filesystem::path& good,const std::filesystem::path& bad){
    Engine::PluginManager m(make_policy(good,bad)); assert(m.load(good));
    auto original=m.acquire("dynamic-test"); assert(original);
    assert(!m.reload(bad)); auto still=m.acquire("dynamic-test");
    assert(still&&still.get()==original.get());
    assert(m.reload(good)); auto replaced=m.acquire("dynamic-test");
    assert(replaced&&replaced.get()!=original.get());
}
void security(const std::filesystem::path& good,const std::filesystem::path& bad){
    auto p=make_policy(good,bad); Engine::PluginManager m(p);
    assert(!m.load(bad)); assert(m.size()==0);
    p.trusted_sha256.clear(); Engine::PluginManager untrusted(p);
    assert(!untrusted.load(good)); assert(untrusted.size()==0);
}
}
int main(int argc,char**argv){
    assert(argc==4); const auto good=std::filesystem::canonical(argv[1]);
    const auto bad=std::filesystem::canonical(argv[2]); const std::string mode=argv[3];
    if(mode=="unit")unit(); else if(mode=="integration")integration(good,bad);
    else if(mode=="concurrency")concurrency(good,bad); else if(mode=="stress")stress(good,bad);
    else if(mode=="recovery")recovery(good,bad); else if(mode=="security")security(good,bad);
    else assert(false);
}
