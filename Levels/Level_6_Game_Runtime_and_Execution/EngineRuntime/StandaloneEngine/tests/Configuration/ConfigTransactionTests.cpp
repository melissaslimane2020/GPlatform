#include "Engine/Configuration/ConfigTransactions.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>
#include <vector>
using namespace Engine;
namespace {
void setup(ConfigIntelligence& c) {
    assert(c.register_setting({"render.scale",1.0,0.5,2.0,{},false}));
    assert(c.register_setting({"network.enabled",true,{},{},{},false}));
    assert(c.register_setting({"network.timeout",std::int64_t(5000),100.0,60000.0,{},false}));
    assert(c.register_setting({"auth.secret",std::string("initial"),{},{},{},true}));
}
void unit() {
    ConfigIntelligence c; setup(c); auto initial=c.resolve({"linux","Release","development","demo","default"}); assert(initial);
    ConfigTransactionManager manager(c,initial.value());
    auto tx=manager.begin(); assert(tx); assert(tx.value().set("render.scale",1.5));
    assert(std::get<double>(tx.value().get("render.scale").value())==1.5);
    assert(!tx.value().set("unknown",true));
    assert(tx.value().commit()); assert(manager.revision()==1);
    assert(std::get<double>(manager.snapshot()->values.at("render.scale"))==1.5);
    assert(!tx.value().commit());
    auto first=manager.begin(); auto stale=manager.begin(); assert(first&&stale);
    assert(first.value().set("render.scale",1.6)); assert(first.value().commit());
    assert(stale.value().set("render.scale",1.7)); assert(!stale.value().commit());
    assert(manager.revision()==2);
    assert(std::get<double>(manager.snapshot()->values.at("render.scale"))==1.6);
}
void integration() {
    ConfigIntelligence c; setup(c);
    assert(c.add_validator([](const ConfigSnapshot& s) {
        if (!std::get<bool>(s.values.at("network.enabled")) &&
            std::get<std::int64_t>(s.values.at("network.timeout")) < 15000)
            return Result<void>::failure(ErrorCode::InvalidArgument,"Disabled network requires a long timeout");
        return Result<void>::success();
    }));
    auto initial=c.resolve({"linux","Release","development","demo","default"}); assert(initial);
    ConfigTransactionManager manager(c,initial.value());
    auto tx=manager.begin(); assert(tx); assert(tx.value().set("render.scale",1.8));
    assert(tx.value().set("network.enabled",false));
    assert(!tx.value().commit()); // Whole candidate rejected; no partial publication.
    assert(manager.revision()==0);
    assert(std::get<double>(manager.snapshot()->values.at("render.scale"))==1.0);
    assert(tx.value().set("network.timeout",std::int64_t(20000)));
    assert(tx.value().commit()); assert(manager.revision()==1);
}
void concurrency() {
    ConfigIntelligence c; setup(c); auto initial=c.resolve({"linux","Release","development","demo","default"}); assert(initial);
    ConfigTransactionManager manager(c,initial.value());
    std::atomic<bool> failed{false}; std::vector<std::thread> readers;
    for(int t=0;t<8;++t) readers.emplace_back([&] {
        for(int i=0;i<10000;++i) {
            auto s=manager.snapshot();
            const auto scale=std::get<double>(s->values.at("render.scale"));
            if(scale<0.5||scale>2.0) failed=true;
        }
    });
    for(int i=0;i<500;++i) {
        auto tx=manager.begin(); assert(tx);
        const double value=(i%2)?1.25:1.75;
        assert(tx.value().set("render.scale",value));
        assert(tx.value().commit());
    }
    for(auto& t:readers)t.join(); assert(!failed.load()); assert(manager.revision()==500);
}
void stress() {
    ConfigIntelligence c; setup(c); auto initial=c.resolve({"linux","Release","development","demo","default"}); assert(initial);
    ConfigTransactionManager manager(c,initial.value());
    constexpr int count=10000; auto start=std::chrono::steady_clock::now();
    for(int i=0;i<count;++i) { auto tx=manager.begin(); assert(tx); assert(tx.value().set("render.scale",(i%2)?1.1:1.9)); assert(tx.value().commit()); }
    auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();
    std::cout<<"commits,elapsed_ns,commits_per_second\n"<<count<<','<<ns<<','<<(ns?1.0e9*count/ns:0)<<'\n';
}
void recovery() {
    ConfigIntelligence c; setup(c); auto initial=c.resolve({"linux","Release","development","demo","default"}); assert(initial);
    ConfigTransactionManager manager(c,initial.value());
    auto tx=manager.begin(); assert(tx); assert(tx.value().set("render.scale",99.0));
    assert(!tx.value().commit()); assert(manager.revision()==0);
    assert(std::get<double>(manager.snapshot()->values.at("render.scale"))==1.0);
    assert(tx.value().set("render.scale",1.25)); assert(tx.value().commit());
    auto abandoned=manager.begin(); assert(abandoned); abandoned.value().rollback();
    assert(!abandoned.value().commit()); assert(manager.revision()==1);
}
void security() {
    ConfigIntelligence c; setup(c); auto initial=c.resolve({"linux","Release","development","demo","default"}); assert(initial);
    auto forged=initial.value(); forged.origins.at("auth.secret").sensitive=false;
    assert(!c.validate_candidate(forged));
    ConfigTransactionManager manager(c,initial.value());
    auto tx=manager.begin(); assert(tx); assert(tx.value().set("auth.secret",std::string("rotated-secret")));
    assert(tx.value().commit());
    auto explanation=c.explain(*manager.snapshot(),"auth.secret");
    assert(explanation && explanation.value().redacted && !explanation.value().value);
}
}
int main(int argc,char**argv) {
    assert(argc==2); std::string mode=argv[1];
    if(mode=="unit")unit(); else if(mode=="integration")integration();
    else if(mode=="concurrency")concurrency(); else if(mode=="stress")stress();
    else if(mode=="recovery")recovery(); else if(mode=="security")security(); else assert(false);
}
