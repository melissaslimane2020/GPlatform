#include <GPlatform/Events/Events.hpp>
#include <cassert>
#include <chrono>
#include <string>
#include <stdexcept>
using namespace GPlatform::Events;
struct RoutedContractEvent{int value=0;};
struct UnregisteredRouteEvent{};
template<>struct GPlatform::Events::EventSchema<RoutedContractEvent>{
 static constexpr std::uint32_t Version=3;
 static EventSchemaDescriptor Descriptor(){EventSchemaDescriptor d;d.name="foundation.routed-contract";d.owner="Level1.Foundation";d.version=Version;d.compatibility=SchemaCompatibility::Backward;d.classification=DataClassification::Confidential;d.maxPayloadBytes=4096;d.durable=true;d.retentionDays=30;d.deletionPolicy=EventDeletionPolicy::DeleteAfterRetention;EventSchemaField field;field.name="value";field.type="int";field.classification=DataClassification::Confidential;d.fields.push_back(field);d.allowedConsumers={"consumer-a"};d.maxContextBytes=128;return d;}
 static bool Validate(const RoutedContractEvent&e,std::string&error){if(e.value<0){error="value must be non-negative";return false;}return true;}
};
int main(){
 EventRouter defaultDeny;assert(!defaultDeny.Explain(typeid(UnregisteredRouteEvent),EventContext{}).allowed);defaultDeny.SetAllowUnregisteredLocal(true);assert(defaultDeny.Explain(typeid(UnregisteredRouteEvent),EventContext{}).allowed);assert(!defaultDeny.Explain(typeid(UnregisteredRouteEvent),EventContext{},true).allowed);EventRouter versioned;EventRouteRule v1;v1.version=1;v1.channel="events";v1.tenantId="tenant-a";assert(versioned.AddRule(typeid(RoutedContractEvent),v1));
 EventContext routeContext;routeContext.channel="events";routeContext.tenantId="tenant-a";assert(versioned.Allows(typeid(RoutedContractEvent),routeContext,true));assert(!versioned.Allows(typeid(RoutedContractEvent),"events"));
 EventRouteRule v2=v1;v2.version=2;v2.tenantId="tenant-b";assert(versioned.AddRule(typeid(RoutedContractEvent),v2));
 assert(!versioned.Allows(typeid(RoutedContractEvent),routeContext,true));auto deniedRoute=versioned.Explain(typeid(RoutedContractEvent),routeContext,true);assert(!deniedRoute.allowed&&deniedRoute.ruleVersion==2&&!deniedRoute.reason.empty());routeContext.tenantId="tenant-b";assert(versioned.Allows(typeid(RoutedContractEvent),routeContext,true));auto allowedRoute=versioned.Explain(typeid(RoutedContractEvent),routeContext,true);assert(allowedRoute.allowed&&allowedRoute.ruleVersion==2);
 assert(!versioned.AddRule(typeid(RoutedContractEvent),v1));
 EventRouter fieldRouter;EventRouteRule noFieldRule;noFieldRule.version=1;noFieldRule.channel="events";noFieldRule.tenantId="tenant-b";assert(fieldRouter.AddRule(typeid(RoutedContractEvent),noFieldRule));assert(!fieldRouter.Explain(typeid(RoutedContractEvent),routeContext,true,{"secret"},true).allowed);EventRouteRule fieldRule;fieldRule.version=1;fieldRule.channel="events";fieldRule.tenantId="tenant-b";fieldRule.allowedFields={"permitted"};assert(fieldRouter.AddRule(typeid(RoutedContractEvent),fieldRule));auto fieldDenied=fieldRouter.Explain(typeid(RoutedContractEvent),routeContext,true,{"secret"},true);assert(!fieldDenied.allowed&&fieldDenied.reason.find("schema fields")!=std::string::npos);assert(fieldRouter.Explain(typeid(RoutedContractEvent),routeContext,true,{},true).allowed);
 EventBus strictLocal;assert(strictLocal.Schemas().Register<RoutedContractEvent>());EventContext unconfigured;unconfigured.channel="workspace.events";unconfigured.schemaVersion=3;unconfigured.classification=DataClassification::Confidential;assert(strictLocal.Publish(RoutedContractEvent{1},unconfigured).status==EventStatus::Rejected);strictLocal.Shutdown();
 EventBus bus;assert(bus.Schemas().Register<RoutedContractEvent>());
 auto descriptor=bus.Schemas().Find<RoutedContractEvent>();assert(descriptor&&descriptor->version==3&&descriptor->durable);
 std::string error;assert(!bus.Schemas().Validate(RoutedContractEvent{1},2,error));assert(error=="Event schema version mismatch");
 bus.Router().Add(typeid(RoutedContractEvent),"workspace.events");
 EventRouteRule scoped;scoped.version=1;scoped.channel="workspace.events";scoped.tenantId="tenant-a";scoped.workspaceId="project-7";scoped.projectId="project-9";scoped.partitionPrefix="partition-";scoped.minSchemaVersion=3;scoped.maxSchemaVersion=3;scoped.allowedFields={"value"};assert(bus.Router().AddRule(typeid(RoutedContractEvent),scoped));
 assert(!bus.Router().Allows(typeid(UnregisteredRouteEvent),EventContext{},true));
 int received=0;EventSubscriptionOptions options;options.channel="workspace.events";options.tenantId="tenant-a";options.workspaceId="project-7";options.projectId="project-9";options.consumerId="consumer-a";
 auto subscription=bus.Subscribe<RoutedContractEvent>([&](const auto&e){received+=e.value;},options);auto unauthorizedOptions=options;unauthorizedOptions.consumerId="consumer-b";bool consumerDenied=false;try{auto unauthorized=bus.Subscribe<RoutedContractEvent>([](const auto&){},unauthorizedOptions);(void)unauthorized;}catch(const std::invalid_argument&){consumerDenied=true;}assert(consumerDenied);
 EventContext context;context.channel="workspace.events";context.tenantId="tenant-a";context.schemaVersion=3;context.workspaceId="project-7";context.projectId="project-9";context.partitionKey="partition-42";context.classification=DataClassification::Confidential;assert(context.id);
 assert(bus.Publish(RoutedContractEvent{4},context).delivered==1);assert(received==4);auto oversized=context;oversized.source=std::string(200,'x');assert(bus.Publish(RoutedContractEvent{1},oversized).status==EventStatus::ValidationFailed);
 auto history=bus.History();assert(!history.empty()&&history.front().redacted);assert(history.front().context.source.empty()&&history.front().context.idempotencyKey.empty()&&history.front().context.traceIdHex.empty()&&history.front().reason=="redacted by event classification policy");
 auto restricted=context;restricted.classification=DataClassification::Restricted;restricted.source="private-source";restricted.producerId="private-producer";restricted.tenantId="tenant-a";assert(bus.Publish(RoutedContractEvent{1},restricted).delivered==1);auto restrictedHistory=bus.History();assert(!restrictedHistory.empty()&&restrictedHistory.front().redacted&&restrictedHistory.front().context.tenantId.empty()&&restrictedHistory.front().context.workspaceId.empty()&&restrictedHistory.front().context.projectId.empty());
 auto wrongTenant=context;wrongTenant.tenantId="tenant-b";assert(bus.Publish(RoutedContractEvent{8},wrongTenant).status==EventStatus::Rejected);assert(received==4);
 auto wrongRoute=context;wrongRoute.channel="diagnostics";assert(bus.Publish(RoutedContractEvent{2},wrongRoute).status==EventStatus::Rejected);assert(received==4);
 assert(bus.Router().Remove(typeid(RoutedContractEvent),"workspace.events"));assert(bus.Router().RemoveRule(typeid(RoutedContractEvent),1));assert(!bus.Router().HasRoutes(typeid(RoutedContractEvent)));bus.Router().SetAllowUnregisteredLocal(false);assert(bus.Publish(RoutedContractEvent{1},context).status==EventStatus::Rejected);
 EventRetryPolicy retry;retry.initialDelay=std::chrono::milliseconds{100};retry.maxDelay=std::chrono::milliseconds{500};retry.jitterRatio=0.25;assert(retry.Valid());
 auto jittered=retry.DelayForJittered(2,42);assert(jittered.count()>=0&&jittered<=retry.maxDelay);assert(retry.DelayForJittered(2,42)==jittered);
 bus.Shutdown(true);
}
