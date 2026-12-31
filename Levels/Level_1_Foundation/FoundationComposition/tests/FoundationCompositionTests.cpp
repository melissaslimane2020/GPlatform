#include <GPlatform/Foundation/FoundationComposition.hpp>
#include <algorithm>
#include <cassert>
#include <memory>
#include <string>
#include <stdexcept>
#include <vector>
using namespace GPlatform;
namespace {
struct Probe { std::string name; std::vector<std::string>* events; };
Foundation::FoundationServiceLifecycle<Probe> makeLifecycle(const std::shared_ptr<Probe>&) {
    Foundation::FoundationServiceLifecycle<Probe> l;
    l.initialize=[](Probe& s){s.events->push_back("init:"+s.name);return Subsystems::Result<void>::Success();};
    l.start=[](Probe& s){s.events->push_back("start:"+s.name);return Subsystems::Result<void>::Success();};
    l.stop=[](Probe& s){s.events->push_back("stop:"+s.name);return Subsystems::Result<void>::Success();};
    l.shutdown=[](Probe& s){s.events->push_back("shutdown:"+s.name);return Subsystems::Result<void>::Success();};
    return l;
}
Subsystems::SubsystemDependency dep(const char* id) {
    return {Subsystems::SubsystemId{id},Subsystems::DependencyKind::Required,{},{}};
}
void dependencyOrderAndOwnership() {
    std::vector<std::string> events; std::weak_ptr<Probe> weak;
    {
        Foundation::FoundationComposition c;
        auto ev=std::make_shared<Probe>(Probe{"events",&events});
        auto jobs=std::make_shared<Probe>(Probe{"jobs",&events});
        auto mem=std::make_shared<Probe>(Probe{"memory",&events}); weak=mem;
        assert(c.RegisterService(Subsystems::SubsystemId{"events"},ev,makeLifecycle(ev),{1,0,0},{dep("jobs")}));
        assert(c.RegisterService(Subsystems::SubsystemId{"jobs"},jobs,makeLifecycle(jobs),{1,0,0},{dep("memory")}));
        assert(c.RegisterService(Subsystems::SubsystemId{"memory"},mem,makeLifecycle(mem)));
        ev.reset(); jobs.reset(); mem.reset(); assert(!weak.expired());
        auto plan=c.Initialize("desktop"); assert(plan);
        assert(plan.Value().startup_order[0].value=="memory");
        assert(plan.Value().startup_order[1].value=="jobs");
        assert(plan.Value().startup_order[2].value=="events");
        int notifications=0;
        auto subscription=c.Subscribe({[&](const Subsystems::SubsystemId& id,Subsystems::LifecycleState,Subsystems::LifecycleState next){
            ++notifications; (void)c.State(id); assert(next!=Subsystems::LifecycleState::Registered);
        },{}});
        assert(subscription); assert(c.Start()); assert(c.Stop()); assert(c.Shutdown());
        assert(c.State(Subsystems::SubsystemId{"events"})==Subsystems::LifecycleState::Stopped);
        assert(notifications>=9);
        const std::vector<std::string> expected{
            "init:memory","init:jobs","init:events","start:memory","start:jobs","start:events",
            "stop:events","stop:jobs","stop:memory","shutdown:events","shutdown:jobs","shutdown:memory"};
        assert(events==expected);
        auto late=std::make_shared<Probe>(Probe{"late",&events});
        assert(!c.RegisterService(Subsystems::SubsystemId{"late"},late,makeLifecycle(late)));
    }
    assert(weak.expired());
}
void rollbackPreservesCleanupErrors() {
    std::vector<std::string> events; Foundation::FoundationComposition c;
    auto stable=std::make_shared<Probe>(Probe{"stable",&events});
    auto bad=std::make_shared<Probe>(Probe{"bad",&events});
    auto a=makeLifecycle(stable);
    a.stop=[](Probe& s){s.events->push_back("stop:"+s.name);return Subsystems::Result<void>::Failure({Subsystems::ErrorCode::Busy,"stop cleanup rejected",s.name});};
    a.shutdown=[](Probe& s){s.events->push_back("shutdown:"+s.name);return Subsystems::Result<void>::Failure({Subsystems::ErrorCode::InvalidState,"shutdown cleanup rejected",s.name});};
    auto b=makeLifecycle(bad);
    b.initialize=[](Probe& s){s.events->push_back("init:"+s.name);return Subsystems::Result<void>::Failure({Subsystems::ErrorCode::CallbackFailed,"primary init failure",s.name});};
    assert(c.RegisterService(Subsystems::SubsystemId{"stable"},stable,std::move(a)));
    assert(c.RegisterService(Subsystems::SubsystemId{"bad"},bad,std::move(b),{1,0,0},{dep("stable")}));
    auto result=c.Initialize(); assert(!result&&result.Error().code==Subsystems::ErrorCode::CallbackFailed);
    const auto failures=c.Diagnostics().Failures(); assert(failures.size()==2);
    assert(std::any_of(failures.begin(),failures.end(),[](const auto& f){return f.error.code==Subsystems::ErrorCode::Busy;}));
    assert(std::any_of(failures.begin(),failures.end(),[](const auto& f){return f.error.code==Subsystems::ErrorCode::InvalidState;}));
}
void shutdownAggregatesFailures() {
    std::vector<std::string> events; Foundation::FoundationComposition c;
    auto p=std::make_shared<Probe>(Probe{"faulty",&events}); auto l=makeLifecycle(p);
    l.stop=[](Probe& s){s.events->push_back("stop:"+s.name);return Subsystems::Result<void>::Failure({Subsystems::ErrorCode::Busy,"stop failed",s.name});};
    l.shutdown=[](Probe& s){s.events->push_back("shutdown:"+s.name);return Subsystems::Result<void>::Failure({Subsystems::ErrorCode::InvalidState,"shutdown failed",s.name});};
    assert(c.RegisterService(Subsystems::SubsystemId{"faulty"},p,std::move(l))); assert(c.Initialize()); assert(c.Start());
    auto r=c.Shutdown(); assert(!r&&r.Error().code==Subsystems::ErrorCode::Busy);
    assert(r.Error().recovery_failures.size()==1);
    assert(r.Error().recovery_failures[0].find("shutdown failed")!=std::string::npos);
    assert(c.State(Subsystems::SubsystemId{"faulty"})==Subsystems::LifecycleState::Failed);
}
void destructorPerformsBestEffortShutdown() {
    std::vector<std::string> events;
    {
        Foundation::FoundationComposition c;
        auto service=std::make_shared<Probe>(Probe{"scoped",&events});
        assert(c.RegisterService(Subsystems::SubsystemId{"scoped"},service,makeLifecycle(service)));
        assert(c.Initialize());
    }
    const std::vector<std::string> expected{"init:scoped","shutdown:scoped"};
    assert(events==expected);
}
void rejectsInvalidAndDuplicateServices() {
    std::vector<std::string> events; Foundation::FoundationComposition c;
    auto p=std::make_shared<Probe>(Probe{"same",&events});
    assert(c.RegisterService(Subsystems::SubsystemId{"same"},p,makeLifecycle(p)));
    auto duplicate=c.RegisterService(Subsystems::SubsystemId{"same"},p,makeLifecycle(p));
    assert(!duplicate&&duplicate.Error().code==Subsystems::ErrorCode::AlreadyExists);
    Foundation::FoundationServiceLifecycle<Probe> l;
    l.initialize=[](Probe&){return Subsystems::Result<void>::Success();};
    l.shutdown=[](Probe&){return Subsystems::Result<void>::Success();};
    auto null=c.RegisterService(Subsystems::SubsystemId{"null"},std::shared_ptr<Probe>{},std::move(l));
    assert(!null&&null.Error().code==Subsystems::ErrorCode::InvalidArgument);
}

void observerSubscriptionsAreMovableAndScoped() {
    std::vector<std::string> events;
    Foundation::FoundationComposition c;
    auto service=std::make_shared<Probe>(Probe{"observer", &events});
    assert(c.RegisterService(Subsystems::SubsystemId{"observer"},service,makeLifecycle(service)));
    int replacedObserverCalls=0;
    int activeObserverCalls=0;
    auto replaced=c.Subscribe({[&](const auto&,auto,auto){++replacedObserverCalls;},{}});
    auto active=c.Subscribe({[&](const auto& id,auto,auto){
        ++activeObserverCalls;
        (void)c.State(id);
        (void)c.Snapshot();
    },{}});
    assert(replaced && active);
    replaced=std::move(active);
    assert(replaced && !active);
    assert(c.Initialize());
    assert(activeObserverCalls==1);
    assert(replacedObserverCalls==0);
    replaced.Reset();
    assert(!replaced);
    assert(c.Start());
    assert(c.Shutdown());
    assert(activeObserverCalls==1);
}
void observerExceptionsAreContainedAndDiagnosed() {
    std::vector<std::string> events;
    Foundation::FoundationComposition c;
    auto service=std::make_shared<Probe>(Probe{"throwing-observer", &events});
    assert(c.RegisterService(Subsystems::SubsystemId{"throwing-observer"},service,makeLifecycle(service)));
    auto subscription=c.Subscribe({[](const auto&,auto,auto){throw std::runtime_error("observer fault");},{}});
    assert(subscription);
    assert(c.Initialize());
    const auto failures=c.Diagnostics().Failures();
    assert(std::any_of(failures.begin(),failures.end(),[](const auto& failure){
        return failure.error.code==Subsystems::ErrorCode::CallbackFailed &&
               failure.error.message.find("Observer state callback threw")!=std::string::npos;
    }));
}
void initializationIsOneShotAfterFailureOrSuccess() {
    std::vector<std::string> events;
    Foundation::FoundationComposition c;
    auto service=std::make_shared<Probe>(Probe{"one-shot", &events});
    assert(c.RegisterService(Subsystems::SubsystemId{"one-shot"},service,makeLifecycle(service)));
    assert(c.Initialize());
    auto second=c.Initialize();
    assert(!second && second.Error().code==Subsystems::ErrorCode::InvalidState);
    auto late=std::make_shared<Probe>(Probe{"late-after-second-init", &events});
    auto registration=c.RegisterService(Subsystems::SubsystemId{"late-after-second-init"},late,makeLifecycle(late));
    assert(!registration && registration.Error().code==Subsystems::ErrorCode::InvalidState);
    assert(c.Shutdown());
}
}
int main(){dependencyOrderAndOwnership();rollbackPreservesCleanupErrors();shutdownAggregatesFailures();destructorPerformsBestEffortShutdown();rejectsInvalidAndDuplicateServices();observerSubscriptionsAreMovableAndScoped();observerExceptionsAreContainedAndDiagnosed();initializationIsOneShotAfterFailureOrSuccess();}
