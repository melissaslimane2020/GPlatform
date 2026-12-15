#include "Engine/Configuration/ConfigIntelligence.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <iostream>
#include <thread>
#include <vector>
using namespace Engine;
namespace {
void populate(ConfigIntelligence& c){
    assert(c.register_setting({"render.scale",1.0,0.5,2.0,{},false}));
    assert(c.register_setting({"render.backend",std::string("auto"),{},{},{"auto","vulkan","opengl"},false}));
    assert(c.register_setting({"network.enabled",true,{},{},{},false}));
    assert(c.register_setting({"network.timeout_ms",std::int64_t(5000),100.0,60000.0,{},false}));
    assert(c.register_setting({"auth.token",std::string(""),{},{},{},true}));
    assert(c.add_layer({"engine",ConfigScope::Engine,{},{{"render.scale",1.25},{"network.timeout_ms",std::int64_t(8000)}}}));
    ConfigSelector linuxSelector;linuxSelector.platform="linux";
    assert(c.add_layer({"linux-platform",ConfigScope::Platform,linuxSelector,{{"render.backend",std::string("vulkan")}}}));
    ConfigSelector prod;prod.environment="production";
    assert(c.add_layer({"production",ConfigScope::Environment,prod,{{"network.enabled",false},{"network.timeout_ms",std::int64_t(12000)}}}));
    ConfigSelector profile;profile.profile="cinematic";
    assert(c.add_layer({"cinematic-profile",ConfigScope::Profile,profile,{{"render.scale",1.75}}}));
}
void unit(){
    ConfigIntelligence c;populate(c);auto s=c.resolve({"linux","Release","production","demo","cinematic"});assert(s);
    assert(std::get<double>(s.value().values.at("render.scale"))==1.75);
    assert(std::get<std::string>(s.value().values.at("render.backend"))=="vulkan");
    assert(!c.add_layer({"bad",ConfigScope::Runtime,{},{{"render.scale",4.0}}}));
    assert(!c.add_layer({"wrong-type",ConfigScope::Runtime,{},{{"network.enabled",std::string("yes")}}}));
    assert(!c.add_layer({"unknown",ConfigScope::Runtime,{},{{"made.up",true}}}));
}
void integration(){
    ConfigIntelligence c;populate(c);ConfigSelector linuxSelector;linuxSelector.platform="linux";
    assert(c.add_layer({"linux-project",ConfigScope::Project,linuxSelector,{{"render.scale",1.5}}}));
    ConfigSelector user;user.profile="cinematic";
    assert(c.add_layer({"user-cinematic",ConfigScope::User,user,{{"render.scale",1.9}}}));
    auto a=c.resolve({"linux","Release","production","demo","cinematic"});assert(a);
    // User scope outranks profile scope; selector specificity only breaks equal-scope ties.
    assert(std::get<double>(a.value().values.at("render.scale"))==1.9);
    auto origin=c.explain(a.value(),"render.scale");assert(origin&&origin.value().origin.layer=="user-cinematic");
    auto other=c.resolve({"windows","Debug","development","demo","default"});assert(other);
    assert(std::get<std::string>(other.value().values.at("render.backend"))=="auto");
}
void concurrency(){
    ConfigIntelligence c;populate(c);std::atomic<bool> failed{false};std::vector<std::thread> readers;
    for(int t=0;t<8;++t)readers.emplace_back([&]{for(int i=0;i<3000;++i){auto s=c.resolve({"linux","Release","production","demo","cinematic"});if(!s||std::get<double>(s.value().values.at("render.scale"))!=1.75)failed=true;}});
    for(auto& t:readers)t.join();assert(!failed.load());
}
void stress(){
    ConfigIntelligence c;populate(c);constexpr int n=50000;auto begin=std::chrono::steady_clock::now();
    for(int i=0;i<n;++i)assert(c.resolve({"linux","Release","production","demo","cinematic"}));
    auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-begin).count();
    std::cout<<"resolutions,elapsed_ns,resolutions_per_second\n"<<n<<','<<ns<<','<<(ns?1.0e9*n/ns:0)<<'\n';
}
void recovery(){
    ConfigIntelligence c;populate(c);assert(c.add_validator([](const ConfigSnapshot& s){
        if(!std::get<bool>(s.values.at("network.enabled"))&&std::get<std::int64_t>(s.values.at("network.timeout_ms"))<15000)
            return Result<void>::failure(ErrorCode::InvalidArgument,"Production timeout too small");
        return Result<void>::success();
    }));
    auto bad=c.resolve({"linux","Release","production","demo","default"});assert(!bad);
    auto good=c.resolve({"linux","Release","development","demo","default"});assert(good);
}
void security(){
    ConfigIntelligence c;populate(c);auto s=c.resolve({"linux","Release","production","demo","default"});assert(s);
    auto secret=c.explain(s.value(),"auth.token");assert(secret&&secret.value().redacted&&!secret.value().value);
    assert(!c.explain(s.value(),"unknown"));
}
}
int main(int argc,char**argv){
    assert(argc==2);std::string mode=argv[1];
    if(mode=="unit")unit();else if(mode=="integration")integration();else if(mode=="concurrency")concurrency();
    else if(mode=="stress")stress();else if(mode=="recovery")recovery();else if(mode=="security")security();else assert(false);
}
