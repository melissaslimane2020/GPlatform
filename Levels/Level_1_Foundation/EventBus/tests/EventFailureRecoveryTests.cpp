#include <GPlatform/Events/Events.hpp>
#include <cassert>
#include <stdexcept>
struct FaultEvent{};
int main(){using namespace GPlatform::Events;EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);int afterFailure=0;auto bad=bus.Subscribe<FaultEvent>([](const FaultEvent&){throw std::runtime_error("injected listener failure");});auto good=bus.Subscribe<FaultEvent>([&](const FaultEvent&){++afterFailure;});auto r=bus.Publish(FaultEvent{});assert(r.status==EventStatus::ListenerFailed);assert(r.delivered==1);assert(afterFailure==1);DeadLetterQueue dlq(1);assert(dlq.Push(DeadLetter{NextEventId(),"FaultEvent",r.message,1}));assert(!dlq.Push(DeadLetter{NextEventId(),"FaultEvent","capacity",1}));assert(dlq.Size()==1);bad.Reset();good.Reset();bus.Shutdown();}
