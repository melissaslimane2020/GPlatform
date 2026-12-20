#include <GPlatform/Events/Events.hpp>
#include <cassert>
#include <chrono>
#include <string>
using namespace GPlatform::Events;
struct RoutedContractEvent{int value=0;};
template<>struct GPlatform::Events::EventSchema<RoutedContractEvent>{
 static constexpr std::uint32_t Version=3;
 static EventSchemaDescriptor Descriptor(){return{"foundation.routed-contract","Level1.Foundation",Version,SchemaCompatibility::Backward,DataClassification::Internal,4096,true,30};}
 static bool Validate(const RoutedContractEvent&e,std::string&error){if(e.value<0){error="value must be non-negative";return false;}return true;}
};
int main(){
 EventBus bus;assert(bus.Schemas().Register<RoutedContractEvent>());
 auto descriptor=bus.Schemas().Find<RoutedContractEvent>();assert(descriptor&&descriptor->version==3&&descriptor->durable);
 std::string error;assert(!bus.Schemas().Validate(RoutedContractEvent{1},2,error));assert(error=="Event schema version mismatch");
 bus.Router().Add(typeid(RoutedContractEvent),"workspace.events");
 int received=0;EventSubscriptionOptions options;options.channel="workspace.events";options.tenantId="tenant-a";
 auto subscription=bus.Subscribe<RoutedContractEvent>([&](const auto&e){received+=e.value;},options);
 EventContext context;context.channel="workspace.events";context.tenantId="tenant-a";context.schemaVersion=3;context.workspaceId="project-7";assert(context.id);
 assert(bus.Publish(RoutedContractEvent{4},context).delivered==1);assert(received==4);
 auto wrongTenant=context;wrongTenant.tenantId="tenant-b";assert(bus.Publish(RoutedContractEvent{8},wrongTenant).status==EventStatus::NoSubscribers);assert(received==4);
 auto wrongRoute=context;wrongRoute.channel="diagnostics";assert(bus.Publish(RoutedContractEvent{2},wrongRoute).status==EventStatus::Rejected);assert(received==4);
 assert(bus.Router().Remove(typeid(RoutedContractEvent),"workspace.events"));assert(!bus.Router().HasRoutes(typeid(RoutedContractEvent)));
 EventRetryPolicy retry;retry.initialDelay=std::chrono::milliseconds{100};retry.maxDelay=std::chrono::milliseconds{500};retry.jitterRatio=0.25;assert(retry.Valid());
 auto jittered=retry.DelayForJittered(2,42);assert(jittered.count()>=0&&jittered<=retry.maxDelay);assert(retry.DelayForJittered(2,42)==jittered);
 bus.Shutdown(true);
}
